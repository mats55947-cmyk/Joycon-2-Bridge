// Joy-Con 2 Bridge, overlay voor Ultrahand/Tesla: wat is er verbonden, aan/uit, en starten met de Switch.
#define TESLA_INIT_IMPL
#include <tesla.hpp>
#include "control.h"

class MainGui : public tsl::Gui {
    static constexpr int READY = 3; // Link_Ready
    static constexpr u64 STOP_TIMEOUT = 8'000'000'000ull;

    tsl::elm::ListItem *m_joycon[2] = {};
    tsl::elm::ToggleListItem *m_power = nullptr, *m_boot = nullptr;
    tsl::elm::ListItem *m_use = nullptr;
    Status m_status = {};
    std::string m_text = "", m_error = "";
    bool m_running = false, m_pending = false, m_want = false;
    u64 m_since = 0;
    u32 m_frame = 0;

    // Brengt de sysmodule stap voor stap in de gevraagde toestand, zonder de overlay te laten hangen
    void applyPower() {
        if (!m_pending) return;
        if (m_running == m_want) {
            if (!m_want) remove(STOP_PATH);
            m_pending = false;
        } else if (m_want) {
            const Result rc = launch();
            char msg[48];
            snprintf(msg, sizeof(msg), "Start failed: 0x%x", rc);
            m_error = R_FAILED(rc) ? msg : "";
            m_text = R_FAILED(rc) ? msg : "Starting...";
            m_pending = false;
        } else {
            m_text = "Stopping...";
            if (armTicksToNs(armGetSystemTick() - m_since) > STOP_TIMEOUT) pmshellTerminateProgram(SYSMODULE_ID);
        }
    }

    void refresh() {
        m_running = running();
        m_status = m_running ? readStatus() : Status{};
        if (!m_pending) m_text = !m_running ? (m_error.empty() ? "Turned off" : m_error.c_str()) : m_status.activity[0] ? m_status.activity : "Starting...";
        applyPower();
        for (int i = 0; i < 2; i++) {
            const int s = m_status.state[i];
            m_joycon[i]->setValue(s == READY ? batteryName(m_status.battery[i]) : s ? "Connecting..." : "Not connected", s != READY);
        }
        static const char *const uses[] = { "Automatic", "Each sideways", "Switch decides" };
        m_use->setValue(uses[readUse()]);
        // Alleen bij verschil: setState start de animatie opnieuw
        if (!m_pending && m_power->getState() != m_running) m_power->setState(m_running);
        if (m_boot->getState() != exists(BOOT_FLAG)) m_boot->setState(!m_boot->getState());
    }

    tsl::elm::ListItem *addAction(tsl::elm::List *list, const char *name, bool (*action)()) {
        auto *item = new tsl::elm::ListItem(name);
        item->setClickListener([this, action](u64 keys) {
            if (!(keys & HidNpadButton_A)) return false;
            const bool ok = action();
            refresh();
            return ok;
        });
        list->addItem(item);
        return item;
    }

  public:
    tsl::elm::Element *createUI() override {
        auto *frame = new tsl::elm::OverlayFrame("Joy-Con 2 Bridge", APP_VERSION_STR " by Mats");
        auto *list = new tsl::elm::List();
        if (!exists(SYSMODULE_FOLDER "/exefs.nsp")) {
            list->addItem(new tsl::elm::CategoryHeader("Not installed yet"));
            list->addItem(new tsl::elm::ListItem("Open the Joy-Con 2 Bridge app once"));
            frame->setContent(list);
            return frame;
        }
        list->addItem(new tsl::elm::CategoryHeader("Connected"));
        m_joycon[0] = new tsl::elm::ListItem("Joy-Con 2 (L)");
        m_joycon[1] = new tsl::elm::ListItem("Joy-Con 2 (R)");
        list->addItem(m_joycon[0]);
        list->addItem(m_joycon[1]);
        list->addItem(new tsl::elm::CustomDrawer([this](tsl::gfx::Renderer *r, s32 x, s32 y, s32 w, s32 h) {
            r->drawString(m_text, false, x + 15, y + 26, 15, r->a(tsl::style::color::ColorDescription));
        }), 40);

        addAction(list, "Find Joy-Con 2", [] { return touch(SEARCH_PATH); });
        addAction(list, "Disconnect all", [] { return touch(DROP_PATH); });

        list->addItem(new tsl::elm::CategoryHeader("Settings"));
        m_use = addAction(list, "Joy-Con use", [] { return nextUse(); });
        m_power = new tsl::elm::ToggleListItem("Joy-Con 2 Bridge", running());
        m_power->setStateChangedListener([this](bool on) {
            m_want = on;
            m_pending = true;
            m_since = armGetSystemTick();
            if (on) remove(STOP_PATH); else touch(STOP_PATH);
        });
        list->addItem(m_power);
        m_boot = new tsl::elm::ToggleListItem("Start with Switch", exists(BOOT_FLAG));
        m_boot->setStateChangedListener([](bool on) { setBoot(on); });
        list->addItem(m_boot);
        refresh();
        frame->setContent(list);
        return frame;
    }

    void update() override {
        if (m_power && ++m_frame % 30 == 0) refresh();
    }
};

class BridgeOverlay : public tsl::Overlay {
  public:
    void initServices() override { pmshellInitialize(); }
    void exitServices() override { pmshellExit(); }
    std::unique_ptr<tsl::Gui> loadInitialGui() override { return initially<MainGui>(); }
};

int main(int argc, char **argv) { return tsl::loop<BridgeOverlay>(argc, argv); }
