// Заряд беспроводных устройств по Bluetooth: наушники и всё, что само сообщает заряд Windows (то же, что в Параметрах → Bluetooth).
// Мыши на USB-приёмнике заряд системе не отдают, у каждого производителя свой протокол. Из них есть только VXE/ATK
// (приёмник 373B): протокол разобран в открытых проектах OpenVXE, svetikas/battery и vxe-battery-tray.
#include "../block.h"
#include <setupapi.h>
#include <dbt.h>
#include <hidsdi.h>
#include <set>

namespace {
// Свойства устройств, как их видит диспетчер устройств
const DEVPROPKEY kName = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};       // FriendlyName
const DEVPROPKEY kConnected = {{0x83da6326, 0x97a6, 0x4088, {0x94, 0x53, 0xa1, 0x92, 0x3f, 0x57, 0x3b, 0x29}}, 15};  // подключено сейчас
const DEVPROPKEY kBattery = {{0x104ea319, 0x6ee2, 0x4701, {0xbd, 0x47, 0x8d, 0xdb, 0xf4, 0x25, 0xbb, 0xe5}}, 2};     // DEVPKEY_Bluetooth_Battery

struct Gadget { std::wstring mac, name; int pct = -1; bool on = false, audio = false; };

// Адрес устройства в коде экземпляра: BTHENUM\DEV_5C5E0A10D956\... или ...&0&5C5E0A10D956_C00000000
std::wstring macOf(const std::wstring& id) {
    auto hex12 = [&](size_t p) { return p + 12 <= id.size() && std::all_of(id.begin() + p, id.begin() + p + 12, iswxdigit); };
    if (size_t p = id.find(L"DEV_"); p != std::wstring::npos && hex12(p + 4)) return id.substr(p + 4, 12);
    if (size_t p = id.rfind(L"&0&"); p != std::wstring::npos && hex12(p + 3)) return id.substr(p + 3, 12);
    return L"";
}

// Приёмник VXE/ATK: вендорская коллекция FF02 с отчётами по 17 байт. Шлём ровно один запрос - заряд (команда 04,
// контрольная сумма 4D-04) - и ждём ответ «08 04 ...», где байт 6 - проценты. Никаких других команд: записи настроек
// у этих мышей идут командой 07, её тут нет и быть не должно.
int vxeBattery() {
    GUID hidGuid;
    HidD_GetHidGuid(&hidGuid);
    HDEVINFO h = SetupDiGetClassDevsW(&hidGuid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (h == INVALID_HANDLE_VALUE) return -1;
    int pct = -1;
    SP_DEVICE_INTERFACE_DATA d{sizeof d};
    for (DWORD i = 0; pct < 0 && SetupDiEnumDeviceInterfaces(h, nullptr, &hidGuid, i, &d); ++i) {
        BYTE buf[1024];
        auto* det = (SP_DEVICE_INTERFACE_DETAIL_DATA_W*)buf;
        det->cbSize = sizeof *det;
        if (!SetupDiGetDeviceInterfaceDetailW(h, &d, det, sizeof buf, nullptr, nullptr)) continue;
        std::wstring path = det->DevicePath;
        CharLowerW(path.data());
        if (path.find(L"vid_373b") == std::wstring::npos) continue;
        HANDLE f = CreateFileW(det->DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (f == INVALID_HANDLE_VALUE) continue;
        PHIDP_PREPARSED_DATA pp{};
        HIDP_CAPS c{};
        if (HidD_GetPreparsedData(f, &pp)) { HidP_GetCaps(pp, &c); HidD_FreePreparsedData(pp); }
        if (c.UsagePage == 0xFF02 && c.InputReportByteLength == 17 && c.OutputReportByteLength == 17) {
            OVERLAPPED rd{}, wr{};
            rd.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            wr.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            BYTE in[17]{}, out[17]{0x08, 0x04};
            out[16] = 0x4D - 0x04;
            DWORD n = 0;
            // Сначала ставим чтение, потом пишем: ответ приходит быстро, и без ждущего чтения он теряется.
            bool reading = ReadFile(f, in, 17, nullptr, &rd) || GetLastError() == ERROR_IO_PENDING;
            if (reading && (WriteFile(f, out, 17, nullptr, &wr) || GetLastError() == ERROR_IO_PENDING) && GetOverlappedResult(f, &wr, &n, TRUE)) {
                const ULONGLONG until = GetTickCount64() + 5000;      // мышь иногда отвечает через пару секунд, а спящая не отвечает - тогда просто без неё
                while (reading && GetTickCount64() < until) {
                    if (WaitForSingleObject(rd.hEvent, (DWORD)(until - GetTickCount64())) != WAIT_OBJECT_0) break;
                    if (!GetOverlappedResult(f, &rd, &n, FALSE)) break;
                    if (n == 17 && in[0] == 0x08 && in[1] == 0x04 && in[6] <= 100) { pct = in[6]; break; }
                    ResetEvent(rd.hEvent);
                    reading = ReadFile(f, in, 17, nullptr, &rd) || GetLastError() == ERROR_IO_PENDING;
                }
            }
            CancelIoEx(f, nullptr);
            GetOverlappedResult(f, &rd, &n, TRUE);
            CloseHandle(rd.hEvent);
            CloseHandle(wr.hEvent);
        }
        CloseHandle(f);
    }
    SetupDiDestroyDeviceInfoList(h);
    return pct;
}

std::vector<Gadget> scan() {
    std::vector<Gadget> all;
    auto at = [&](const std::wstring& mac) -> Gadget& {
        for (auto& g : all) if (g.mac == mac) return g;
        all.push_back({mac});
        return all.back();
    };
    for (const wchar_t* bus : {L"BTHENUM", L"BTHLE"}) {
        HDEVINFO h = SetupDiGetClassDevsW(nullptr, bus, nullptr, DIGCF_ALLCLASSES | DIGCF_PRESENT);
        if (h == INVALID_HANDLE_VALUE) continue;
        SP_DEVINFO_DATA d{sizeof d};
        for (DWORD i = 0; SetupDiEnumDeviceInfo(h, i, &d); ++i) {
            wchar_t id[512];
            if (!SetupDiGetDeviceInstanceIdW(h, &d, id, 512, nullptr)) continue;
            const std::wstring s = id, mac = macOf(s);
            if (mac.empty()) continue;
            DEVPROPTYPE t;
            BYTE b[512]{};
            Gadget& g = at(mac);
            if (s.find(L"{0000110B") != std::wstring::npos || s.find(L"{0000111E") != std::wstring::npos) g.audio = true;   // звук и гарнитура
            if (SetupDiGetDevicePropertyW(h, &d, &kBattery, &t, b, sizeof b, nullptr, 0) && t == DEVPROP_TYPE_BYTE && b[0] <= 100) g.pct = b[0];
            if (s.find(L"\\DEV_") == std::wstring::npos) continue;   // имя и связь берём у самого устройства, а не у его служб
            if (SetupDiGetDevicePropertyW(h, &d, &kConnected, &t, b, sizeof b, nullptr, 0) && t == DEVPROP_TYPE_BOOLEAN) g.on = g.on || b[0] != 0;
            if (SetupDiGetDevicePropertyW(h, &d, &kName, &t, b, sizeof b - 2, nullptr, 0) && t == DEVPROP_TYPE_STRING && g.name.empty()) g.name = (const wchar_t*)b;
        }
        SetupDiDestroyDeviceInfoList(h);
    }
    // Подключённые наушники остаются и без заряда: о них бывает всплывашка, а в строке их не видно.
    std::erase_if(all, [](auto& g) { return !g.on || g.name.empty() || (g.pct < 0 && !g.audio); });
    return all;
}
}

class GadgetsBlock : public Block {
public:
    explicit GadgetsBlock(Host& h) : Block(h) { me = this; }
    ~GadgetsBlock() override { stop(); if (me == this) me = nullptr; }
    const wchar_t* page() override { return L""; }
    // В свёрнутом виде - только то, что садится: от 30% и ниже, уходит после 35%, чтобы не мигать на границе.
    bool pinnedChip() override { return std::any_of(list_.begin(), list_.end(), [this](auto& d) { return chipped(d); }); }

    // Читаем при запуске и пробуждении, раз в 3 минуты и когда что-то подключили или отключили. Во сне - никогда.
    void start() override {
        if (!host.cfg().devices || wnd_) return;
        static const ATOM cls = [] {
            WNDCLASSW c{};
            c.lpfnWndProc = proc; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = LITT_NAME(L"LittGadgets");
            return RegisterClassW(&c);
        }();
        // Обычное скрытое окно, а не HWND_MESSAGE: сообщения о подключении устройств рассылаются только им.
        wnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, MAKEINTATOM(cls), L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (wnd_) {
            SetWindowLongPtrW(wnd_, GWLP_USERDATA, (LONG_PTR)this);
            // Наушники при подключении не добавляют устройств, зато появляются их звуковые выходы: ловим все интерфейсы.
            DEV_BROADCAST_DEVICEINTERFACE_W f{sizeof f, DBT_DEVTYP_DEVICEINTERFACE};
            note_ = RegisterDeviceNotificationW(wnd_, &f, DEVICE_NOTIFY_WINDOW_HANDLE | DEVICE_NOTIFY_ALL_INTERFACE_CLASSES);
        }
        known_ = false;     // после запуска и сна - без всплывашек, просто запоминаем, что подключено
        read(); readMouse();
    }
    void stop() override {
        if (!wnd_) return;
        if (note_) UnregisterDeviceNotification(note_);
        note_ = nullptr;
        DestroyWindow(wnd_);
        list_.clear(); phones_.clear(); lost_.clear();
        low_.clear();
        cardTill_ = 0;
        wnd_ = nullptr;
    }
    UINT tick(bool) override { return host.cfg().devices ? 180000 : 0; }
    void onTick() override { read(); readMouse(); }
    bool step(float dt) override { return GetTickCount64() < cardTill_ && approach(ring_, card_.pct < 0 ? 0 : card_.pct / 100.f, dt, 6); }

    // В раскрытом виде заряд стоит в верхней строке рядом с зарядом ноутбука, его рисует часовой блок через drawGadgets.
    float badges(Rect r, float a) {
        auto& g = host.gfx();
        float x = r.right;
        const float cy = (r.top + r.bottom) / 2;
        for (auto it = list_.rbegin(); it != list_.rend(); ++it) {
            if (it->pct < 0) continue;
            const auto t = std::to_wstring(it->pct) + L"%";
            const bool low = it->pct <= kLow;
            const float tw = g.textWidth(t, 11, theme::mono);
            if (x - tw - 16 < r.left) break;              // не налезать на часы
            g.text(t, {x - tw - 1, r.top, x + 3, r.bottom}, 11, fade(low ? theme::warn : theme::dim, a), Align::Left, theme::mono);
            g.icon(it->audio ? Icon::Headphones : Icon::Device, x - tw - 9, cy, 13, fade(low ? theme::warn : theme::dim, a * (low ? 1 : .8f)));
            x -= tw + 26;
        }
        return r.right - x;
    }
    float chipWidth(Side s) override {
        if (s != Side::Right || list_.empty()) return 0;
        float w = 4;
        for (auto& d : list_) if (chipped(d)) w += 15 + host.gfx().textWidth(std::to_wstring(d.pct) + L"%", 11, theme::mono) + 6;
        return w;
    }
    void drawChip(Side, Rect r, float a) override {   // приглушённо, а когда садится - цветом
        auto& g = host.gfx();
        float x = r.left + 4;
        const float cy = (r.top + r.bottom) / 2;
        for (auto& d : list_) {
            if (!chipped(d)) continue;
            const auto t = std::to_wstring(d.pct) + L"%";
            const ColorF c = fade(d.pct <= kLow ? theme::warn : theme::faint, a);
            g.icon(d.audio ? Icon::Headphones : Icon::Device, x + 6, cy, 13, d.pct <= kLow ? c : fade(theme::dim, a * .8f));
            const float tw = g.textWidth(t, 11, theme::mono);
            const ColorF tc = d.pct <= kLow ? c : fade(theme::dim, a);
            const Rect tr{x + 14, r.top, x + 14 + tw + 2, r.bottom};
            swaps_[d.mac].draw(host, t, 1.f, [&](const std::wstring& s, float k) { g.text(s, tr, 11, fade(tc, k), Align::Left, theme::mono); });
            x += 15 + tw + 6;
        }
    }

private:
    static constexpr int kLow = 20, kShow = 30, kHide = 35;
    std::set<std::wstring> low_;
    bool chipped(const Gadget& d) const { return d.pct >= 0 && low_.count(d.mac); }
    void sortLow() {
        for (auto& d : list_) { if (d.pct >= 0 && d.pct <= kShow) low_.insert(d.mac); else if (d.pct > kHide || d.pct < 0) low_.erase(d.mac); }
        std::erase_if(low_, [this](auto& m) { return std::none_of(list_.begin(), list_.end(), [&](auto& d) { return d.mac == m; }); });
    }
public:
    static inline GadgetsBlock* me = nullptr;
private:
    HWND wnd_{};
    HDEVNOTIFY note_{};
    std::map<std::wstring, Swap> swaps_;   // плавная смена процента у каждого устройства
    std::vector<Gadget> list_;
    bool known_ = false;
    bool busy_ = false, again_ = false, mouseBusy_ = false;
    std::vector<Gadget> phones_;            // то, что по Bluetooth; list_ - вместе с мышью
    std::map<std::wstring, ULONGLONG> lost_;           // пропали, но пока не верим: при подключении связь моргает
    int extra_ = 0;                         // сколько ещё раз спросить заряд: наушники сообщают его через несколько секунд
    Gadget card_; float ring_ = 0; ULONGLONG cardTill_ = 0;     // карточка читает отсюда: заряд может прийти, пока она на экране
    Gadget mouse_;
    ULONGLONG mouseAt_ = 0;

    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (auto* b = (GadgetsBlock*)GetWindowLongPtrW(h, GWLP_USERDATA)) {
            // Событий при подключении десятки: первый взгляд через 0,6 с, мышь на приёмнике ждём подольше
            if (m == WM_DEVICECHANGE && (w == DBT_DEVNODES_CHANGED || w == DBT_DEVICEARRIVAL || w == DBT_DEVICEREMOVECOMPLETE)) {
                if (!b->soon_) b->look(600);
                SetTimer(h, 2, 2500, nullptr);
                return TRUE;
            }
            if (m == WM_TIMER) {
                KillTimer(h, w);
                if (w == 1) { b->soon_ = false; b->read(); } else { b->look(50); b->readMouse(); }
                return 0;
            }
        }
        return DefWindowProcW(h, m, w, l);
    }
    bool soon_ = false;
    void look(UINT ms) { if (wnd_) { soon_ = true; SetTimer(wnd_, 1, ms, nullptr); } }
    static const Gadget* find(const std::vector<Gadget>& v, const std::wstring& mac) { for (auto& g : v) if (g.mac == mac) return &g; return nullptr; }
    // Наушники подключились или отключились: карточка с названием и зарядом. В игре и во сне остров спит и молчит.
    void take(std::vector<Gadget> now) {
        for (auto& g : now) lost_.erase(g.mac);
        if (known_) {
            const ULONGLONG t = GetTickCount64();
            for (auto& g : phones_) if (g.audio && !find(now, g.mac)) {
                const ULONGLONG since = lost_.try_emplace(g.mac, t).first->second;
                if (t - since < 1300) { now.push_back(g); look(1500); }        // первый раз не верим, спросим ещё
                else { lost_.erase(g.mac); card(g, false); }
            }
            for (auto& g : now) if (g.audio && !find(phones_, g.mac)) { card(g, true); extra_ = 5; }
        }
        if (GetTickCount64() < cardTill_ && card_.on) if (auto* g = find(now, card_.mac); g && g->pct != card_.pct) { card_.pct = g->pct; host.relayout(); }
        const bool wait = std::any_of(now.begin(), now.end(), [](auto& g) { return g.audio && g.pct < 0; });
        if (extra_ > 0 && wait && !soon_) { --extra_; look(1500); }
        known_ = true;
        phones_ = std::move(now);
        merge();
    }
    void merge() {
        // Уснувшая мышь не отвечает: ещё 10 минут показываем последний ответ, чтобы строка не мигала.
        auto v = phones_;
        if (mouseAt_ && GetTickCount64() - mouseAt_ < 600000) v.push_back(mouse_);
        if (v.size() == list_.size() && std::equal(v.begin(), v.end(), list_.begin(), [](auto& a, auto& b) { return a.mac == b.mac && a.pct == b.pct && a.name == b.name; })) return;
        list_ = std::move(v);
        sortLow();
        host.relayout();
    }
    void card(const Gadget& d, bool on) {
        if (!host.cfg().popups) return;
        auto& g = host.gfx();
        card_ = d; card_.on = on; ring_ = 0;
        const int ms = on ? 4200 : 2400;
        cardTill_ = GetTickCount64() + ms;
        const float w = std::clamp(56 + std::max(g.textWidth(d.name, 13.5f, theme::ui, 600), 80.f) + (on ? 66 : 22), 230.f, 340.f);
        host.toast(w, ms, [this, w, on](Rect r, float a) {
            auto& g = host.gfx();
            const float cy = (r.top + r.bottom) / 2, l = r.left + 56;
            const bool low = card_.pct >= 0 && card_.pct <= kLow;
            g.circle(r.left + 30, cy, 15, fade(on ? theme::accent : theme::text, a * (on ? .16f : .08f)));
            g.icon(Icon::Headphones, r.left + 30, cy, 17, fade(on ? theme::accent : theme::dim, a));
            float e = r.left + w - 20;
            if (on && card_.pct >= 0) {
                const float x = r.left + w - 32;
                g.ring(x, cy, 16, 0, 1, fade(theme::text, a * .12f), 2.5f);
                g.ring(x, cy, 16, 0, ring_, fade(low ? theme::warn : theme::accent, a), 2.5f);
                g.text(std::to_wstring(card_.pct), {x - 16, cy - 10, x + 16, cy + 10}, 12, fade(low ? theme::warn : theme::text, a), Align::Center, theme::mono);
                e = x - 26;
            }
            g.text(card_.name, {l, cy - 19, e, cy + 1}, 13.5f, fade(on ? theme::text : theme::dim, a), Align::Left, theme::ui, 600);
            g.text(!on ? L"Отключены" : low ? L"Скоро сядут" : L"Подключены", {l, cy + 1, e, cy + 20}, 12.5f, fade(low && on ? theme::warn : theme::dim, a));
        }, true);
    }
    void read() {
#ifdef LITT_LAB
        if (fake_) return;
#endif
        if (!host.cfg().devices) return;
        if (busy_) { again_ = true; return; }
        busy_ = true;
        if (!TrySubmitThreadpoolCallback([](PTP_CALLBACK_INSTANCE, void* c) {
            auto v = scan();
            ((Host*)c)->post([v = std::move(v)]() mutable {
                if (!me) return;
                me->busy_ = false;
                if (!me->wnd_) return;
                me->take(std::move(v));
                if (std::exchange(me->again_, false) && !me->soon_) me->look(300);
            });
        }, &host, nullptr)) busy_ = false;
    }
    void readMouse() {                      // отдельно от наушников: мышь отвечает до пяти секунд
        if (mouseBusy_ || !host.cfg().devices) return;
        mouseBusy_ = true;
        if (!TrySubmitThreadpoolCallback([](PTP_CALLBACK_INSTANCE, void* c) {
            const int pct = vxeBattery();
            ((Host*)c)->post([pct] {
                if (!me) return;
                me->mouseBusy_ = false;
                if (!me->wnd_) return;
                if (pct >= 0) { me->mouse_ = {L"vxe", L"Мышь", pct, true, false}; me->mouseAt_ = GetTickCount64(); }
                me->merge();
            });
        }, &host, nullptr)) mouseBusy_ = false;
    }
#ifdef LITT_LAB
public:
    bool fake_ = false;                     // настоящих опросов больше не ждём
    void lab(int what) {                    // 0 связь моргнула, 1 подключились без заряда, 2 заряд пришёл, 3 садятся, 4 отключились
        std::vector<Gadget> v;
        if (what && what != 4) v.push_back({L"5C5E0A10D956", L"Nothing Headphone (1)", what == 1 ? -1 : what == 2 ? 82 : 12, true, true});
        known_ = fake_ = true;
        take(std::move(v));
    }
#endif
};
#ifdef LITT_LAB
void labPhones(int what) { if (GadgetsBlock::me) GadgetsBlock::me->lab(what); }
#endif
float drawGadgets(Rect r, float a) { return GadgetsBlock::me ? GadgetsBlock::me->badges(r, a) : 0; }
REGISTER_BLOCK(gadgets, GadgetsBlock)
