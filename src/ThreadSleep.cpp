#include "ThreadSleep.h"
#include "ReportConfig.h"
#include <Arduino.h>
#include <Matter.h>
#include <Preferences.h>
#include <app/InteractionModelEngine.h>
#include <app/server/Server.h>
#include <platform/internal/BLEManager.h>
#include <algorithm>
#include <driver/rtc_io.h>
#include <esp_openthread.h>
#include <esp_sleep.h>
#include <openthread/link.h>
#include <thread_sleep_policy.h>

#if !CHIP_CONFIG_PERSIST_SUBSCRIPTIONS
#error "Thread deep sleep requires Matter subscription resumption"
#endif

namespace ThreadSleep {
namespace {
using chip::app::InteractionModelEngine;
using chip::app::ReadHandler;
constexpr char TAG[] = "thread-sleep";
constexpr ThreadTimeouts TIMEOUTS = {
    // Matter can hold back its last acknowledgement for 200 ms. Without it the controller would resend to a sleeping board.
    .settleMs = 400,
    .contactMs = MONITOR_THREAD_CONTACT_TIMEOUT_S * 1000UL,
    .reportMs = MONITOR_THREAD_REPORT_TIMEOUT_S * 1000UL,
    .joinMs = MONITOR_FIRST_JOIN_AWAKE_S * 1000UL,
};
static_assert(TIMEOUTS.contactMs > TIMEOUTS.settleMs && TIMEOUTS.reportMs >= TIMEOUTS.contactMs && MONITOR_REPORT_HEARTBEAT_S > 0);

RTC_DATA_ATTR ReportState reports = {};
RTC_DATA_ATTR uint32_t refreshS = 0;
RTC_DATA_ATTR uint8_t missedReports[UINT8_MAX + 1] = {}; // by fabric index
ThreadAwakeState awake = {};
uint32_t reportedAtMs = 0; // zero until this wakeup has delivered a report
bool refreshAfterUsb;

struct Subscriber {
    uint64_t fabric;
    uint64_t node;
    uint16_t port;
    chip::Inet::IPAddress address;
} subscriber{};

void rememberSubscriber(chip::Transport::SecureSession &session) {
    const auto *fabric = chip::Server::GetInstance().GetFabricTable().FindFabricWithIndex(session.GetFabricIndex());
    const auto &peer = session.GetPeerAddress();
    const auto &ip = peer.GetIPAddress();
    if (!fabric || !ip.IsIPv6() || ip.IsIPv6LinkLocal() || !peer.GetPort()) {
        return;
    }
    Subscriber next{fabric->GetCompressedFabricId(), session.GetPeerNodeId(), peer.GetPort(), ip};
    if (subscriber.fabric == next.fabric && subscriber.node == next.node &&
        subscriber.port == next.port && subscriber.address == ip) {
        return;
    }
    subscriber = next;
    Preferences prefs;
    if (prefs.begin("envmon", false)) {
        prefs.putBytes("subscriber", &subscriber, sizeof(subscriber));
    }
}

// DNS-SD can take longer than the awake window on Thread. Offer the last
// subscriber address to a pending lookup. CASE still authenticates the peer.
void resumeAfterAttach() {
    static bool attached;
    if (attached || !Matter.isThreadConnected()) {
        return;
    }
    attached = true;
    esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
    auto *engine = InteractionModelEngine::GetInstance();
    if (engine->GetNumActiveReadHandlers() || !subscriber.port) {
        return;
    }
    for (const auto &fabric : chip::Server::GetInstance().GetFabricTable()) {
        if (subscriber.fabric != fabric.GetCompressedFabricId() ||
            !engine->SubjectHasPersistedSubscription(fabric.GetFabricIndex(), subscriber.node)) {
            continue;
        }
        chip::DeviceLayer::SystemLayer().StartTimer(chip::System::Clock::Milliseconds32(800),
            [](chip::System::Layer *, void *) {
                chip::Dnssd::ResolvedNodeData hint;
                hint.operationalData.peerId = chip::PeerId(subscriber.fabric, subscriber.node);
                hint.resolutionData.ipAddress[0] = subscriber.address;
                hint.resolutionData.numIPs = 1;
                hint.resolutionData.port = subscriber.port;
                auto &resolver = static_cast<chip::AddressResolve::Impl::Resolver &>(chip::AddressResolve::Resolver::Instance());
                resolver.OnOperationalNodeResolved(hint);
            }, nullptr);
    }
}

bool usbActive() {
    return MONITOR_DISABLE_DEEP_SLEEP || HWCDC::isPlugged();
}

void sleepFor(uint32_t seconds) {
    if (esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(seconds) * 1000000ULL) != ESP_OK) {
        ESP_LOGE(TAG, "Sleep timer setup failed");
        ESP.restart();
        return;
    }
#if MONITOR_BUTTON_WAKEUP
    // Exclude a stuck button to avoid an immediate wake loop.
    if (digitalRead(MONITOR_RESET_PIN) != MONITOR_RESET_ACTIVE_HIGH) {
        rtc_gpio_init(MONITOR_RESET_PIN);
        rtc_gpio_set_direction(MONITOR_RESET_PIN, RTC_GPIO_MODE_INPUT_ONLY);
#if MONITOR_RESET_ACTIVE_HIGH
        rtc_gpio_pullup_dis(MONITOR_RESET_PIN);
        rtc_gpio_pulldown_en(MONITOR_RESET_PIN);
        constexpr auto mode = ESP_EXT1_WAKEUP_ANY_HIGH;
#else
        rtc_gpio_pulldown_dis(MONITOR_RESET_PIN);
        rtc_gpio_pullup_en(MONITOR_RESET_PIN);
        constexpr auto mode = ESP_EXT1_WAKEUP_ANY_LOW;
#endif
        if (esp_sleep_enable_ext1_wakeup_io(1ULL << MONITOR_RESET_PIN, mode) != ESP_OK) {
            ESP_LOGE(TAG, "Button wakeup unavailable");
        }
    }
#endif
    // Arduino shuts BLE down after commissioning. A pairing timeout can leave it advertising.
    if (Matter.isStackStarted() && xTaskGetHandle("nimble_host") != nullptr) {
        auto shutdown = [](intptr_t) { chip::DeviceLayer::Internal::BLEMgr().Shutdown(); };
        if (chip::DeviceLayer::PlatformMgr().ScheduleWork(shutdown, 0) != CHIP_NO_ERROR) {
            ESP_LOGE(TAG, "Cannot schedule BLE shutdown");
        }
        const uint32_t start = millis();
        while (xTaskGetHandle("nimble_host") != nullptr && millis() - start < 1000) {
            delay(10);
        }
    }
    addElapsedTime(reports, seconds + secondsRoundedUp(millis() - reportedAtMs));
    pinMode(LED_BUILTIN, INPUT);
    esp_deep_sleep_start();
}

// New subscriptions can negotiate up to one hour. Never shorten a controller's longer interval.
class SubscriptionPolicy : public ReadHandler::ApplicationCallback {
    CHIP_ERROR OnSubscriptionRequested(ReadHandler &handler, chip::Transport::SecureSession &session) override {
        rememberSubscriber(session);
        constexpr uint16_t limit = kSubscriptionMaxIntervalPublisherLimit;
        if (handler.GetSubscriberRequestedMaxInterval() < limit && handler.SetMaxReportingInterval(limit) != CHIP_NO_ERROR) {
            ESP_LOGW(TAG, "Keeping subscriber's requested interval");
        }
        return CHIP_NO_ERROR;
    }
} subscriptionPolicy;

// An iPhone pairs the board to its own fabric first and Home Assistant joins last, so only the newest fabric counts.
class NewFabricWatcher : public chip::FabricTable::Delegate {
  public:
    void OnFabricCommitted(const chip::FabricTable &, chip::FabricIndex index) override {
        newest = index;
        missedReports[index] = 0;
    }

    // Called with the CHIP lock held.
    bool awaitingSubscription() {
        if (newest != chip::kUndefinedFabricIndex &&
            InteractionModelEngine::GetInstance()->FabricHasAtLeastOneActiveSubscription(newest)) {
            newest = chip::kUndefinedFabricIndex;
        }
        return newest != chip::kUndefinedFabricIndex;
    }

  private:
    chip::FabricIndex newest = chip::kUndefinedFabricIndex;
} newFabric;

// Used to ignore controllers that never subscribed, such as a phone that only took part in the pairing.
bool hasSavedSubscription(chip::FabricIndex fabric) {
    auto *storage = InteractionModelEngine::GetInstance()->GetSubscriptionResumptionStorage();
    auto *saved = storage ? storage->IterateSubscriptions() : nullptr;
    if (!saved) {
        return true; // unknown, so wait for the fabric
    }
    chip::app::SubscriptionResumptionStorage::SubscriptionInfo info;
    bool found = false;
    while (!found && saved->Next(info)) {
        found = info.mFabricIndex == fabric;
    }
    saved->Release();
    return found;
}

// Called with the CHIP lock held. On resumption the stack marks all subscribed paths dirty.
// A Thread attachment alone says nothing about whether a controller received a report.
uint16_t settledInterval() {
    auto *engine = InteractionModelEngine::GetInstance();
    const auto count = engine->GetNumActiveReadHandlers();
    if (!count || count != engine->GetNumActiveReadHandlers(ReadHandler::InteractionType::Subscribe) ||
        engine->GetNumDirtySubscriptions() || engine->GetReportingEngine().GetNumReportsInFlight() ||
        engine->GetNumActiveWriteHandlers()) {
        return 0;
    }
    for (const auto &fabric : chip::Server::GetInstance().GetFabricTable()) {
        const auto index = fabric.GetFabricIndex();
        if (!engine->FabricHasAtLeastOneActiveSubscription(index) && shouldAwaitController(missedReports[index]) &&
            hasSavedSubscription(index)) {
            return 0;
        }
    }
    uint16_t shortest = UINT16_MAX;
    for (unsigned i = 0; i < count; ++i) {
        uint16_t minS, maxS;
        engine->ActiveHandlerAt(i)->GetReportingIntervals(minS, maxS);
        shortest = std::min(shortest, maxS);
    }
    return shortest;
}

// Call once per wakeup. If nobody was reached the network is at fault, not a single controller.
void recordMissedReports() {
    esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
    auto *engine = InteractionModelEngine::GetInstance();
    const auto &fabrics = chip::Server::GetInstance().GetFabricTable();
    if (std::none_of(fabrics.begin(), fabrics.end(), [&](const auto &fabric) {
            return engine->FabricHasAtLeastOneActiveSubscription(fabric.GetFabricIndex());
        })) {
        return;
    }
    for (const auto &fabric : fabrics) {
        const auto index = fabric.GetFabricIndex();
        missedReports[index] = controllerMisses(missedReports[index], engine->FabricHasAtLeastOneActiveSubscription(index));
    }
}

// The battery build stays awake on USB, so time the work that a wakeup on battery would do. Printed once per start.
void logReportTiming(uint32_t now) {
    static uint32_t attachedMs;
    static bool printed;
    if (printed || !Matter.isThreadConnected()) {
        return;
    }
    if (!attachedMs) {
        attachedMs = now;
    }
    esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
    if (!settledInterval()) {
        return;
    }
    printed = true;
    const auto *radio = otLinkGetCounters(esp_openthread_get_instance());
    Serial.printf("Report timing: Thread %lu ms, reports sent %lu ms, %lu frames, %lu retries\n",
                  static_cast<unsigned long>(attachedMs), static_cast<unsigned long>(now),
                  static_cast<unsigned long>(radio->mTxTotal), static_cast<unsigned long>(radio->mTxRetry));
}
} // namespace

void prepareButton() {
#if MONITOR_BUTTON_WAKEUP
    rtc_gpio_hold_dis(MONITOR_RESET_PIN);
    rtc_gpio_deinit(MONITOR_RESET_PIN);
    pinMode(MONITOR_RESET_PIN, MONITOR_RESET_ACTIVE_HIGH ? INPUT_PULLDOWN : INPUT_PULLUP);
#endif
}

void beforeNetwork(const ClimateSample &sample) {
    const uint32_t causes = esp_sleep_get_wakeup_causes();
    if (usbActive() || causes != BIT(ESP_SLEEP_WAKEUP_TIMER)) {
        return;
    }
    const uint32_t seconds = threadIdleSleepS(reports, sample, REPORT_POLICY, refreshS);
    if (seconds) {
        sleepFor(seconds);
    }
}

void retryLater() {
    if (!usbActive()) {
        recordReportFailure(reports);
        sleepFor(nextSleepSeconds(reports, REPORT_POLICY));
    }
}

void begin() {
    esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
    Preferences prefs;
    if (prefs.begin("envmon", false) && prefs.isKey("subscriber")) {
        if (!Matter.isDeviceCommissioned() || prefs.getBytesLength("subscriber") != sizeof(subscriber)) {
            prefs.remove("subscriber");
        } else {
            prefs.getBytes("subscriber", &subscriber, sizeof(subscriber));
        }
    }
    InteractionModelEngine::GetInstance()->RegisterReadHandlerAppCallback(&subscriptionPolicy);
    if (chip::Server::GetInstance().GetFabricTable().AddFabricDelegate(&newFabric) != CHIP_NO_ERROR) {
        ESP_LOGE(TAG, "Cannot watch for new controllers");
    }
    // A node that will disappear between measurements must never route other nodes' traffic.
    using namespace chip::DeviceLayer;
    if (ConnectivityMgr().SetThreadDeviceType(ConnectivityManager::kThreadDeviceType_MinimalEndDevice) != CHIP_NO_ERROR) {
        ESP_LOGE(TAG, "Failed to select Thread end device mode");
    }
    awake.paired = Matter.isDeviceCommissioned();
    restartThreadDeadline(awake, millis());
}

void poll(const ClimateSample &sample, bool buttonPressed) {
    const uint32_t now = millis();
    resumeAfterAttach();
    if (usbActive()) {
        logReportTiming(now);
        restartThreadDeadline(awake, now);
        refreshAfterUsb = true;
        return;
    }

    ThreadStatus status = {.buttonPressed = buttonPressed};
    uint16_t interval = 0;
    {
        esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
        auto &server = chip::Server::GetInstance();
        status.paired = Matter.isDeviceCommissioned();
        status.pairing = !server.GetFailSafeContext().IsFailSafeFullyDisarmed();
        status.commissioning = status.pairing || server.GetCommissioningWindowManager().IsCommissioningWindowOpen();
        status.awaitingSubscription = newFabric.awaitingSubscription();
        status.contacted = InteractionModelEngine::GetInstance()->GetNumActiveReadHandlers() != 0;
        if (status.paired && !status.commissioning && Matter.isThreadConnected()) {
            interval = settledInterval();
            if (interval && refreshAfterUsb) {
                // Start the next sleep budget from a fresh report, even if USB readings were stable.
                auto &engine = InteractionModelEngine::GetInstance()->GetReportingEngine();
                if (engine.SetDirty(chip::app::AttributePathParams{}) == CHIP_NO_ERROR) {
                    refreshAfterUsb = false;
                }
                interval = 0;
            }
        }
    }
    status.reportsSettled = interval != 0;

    switch (nextThreadAction(awake, status, now, TIMEOUTS)) {
    case ThreadAction::Wait:
        break;
    case ThreadAction::SleepAfterReport:
        recordMissedReports();
        recordReportSuccess(reports, sample, true);
        reportedAtMs = awake.settledSinceMs;
        refreshS = threadRefreshIntervalS(interval, MONITOR_THREAD_REPORT_TIMEOUT_S, MONITOR_REPORT_HEARTBEAT_S);
        sleepFor(std::min(refreshS, REPORT_POLICY.measureIntervalS));
        break;
    case ThreadAction::RetryLater:
        recordMissedReports();
        retryLater();
        break;
    case ThreadAction::GiveUpPairing:
        reports = {};
        sleepFor(status.paired ? MONITOR_MEASURE_INTERVAL_S : MONITOR_UNPAIRED_SLEEP_S);
        break;
    }
}
} // namespace ThreadSleep
