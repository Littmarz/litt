// Расписание: сайт вуза, календарь iCal или своё. Кэш в data/schedule.txt, своё в data/pairs.txt. Общее для блоков "Пары" и "Лабы".
#pragma once
#include "block.h"

struct Lesson {
    int start = 0;                        // минуты от полуночи
    int sub = 0;                          // подгруппа, 0 - вся группа
    bool gone = false;                    // пара перенесена с этого места
    std::wstring name, type, room, note;
    int len = 90;                         // ИРНИТУ длительность не пишет
    int own = -1;                         // номер в своём расписании
    int every = 0;                        // своё: 0 - каждую неделю, 1 и 2 - через неделю
    int end() const { return start + len; }
    bool lab() const { return type.find(L"аборатор") != std::wstring::npos; }
    bool exam() const { return type.find(L"кзамен") != std::wstring::npos || type.find(L"онсультац") != std::wstring::npos; }  // автомат за зачёт их не отменяет
};

// Дни считаются целыми числами (от 01.01.1970), так проще складывать и сравнивать.
int today();
int nowMinutes();
int mondayOf(int day);
int dayNumber(int y, int m, int d);
void civil(int day, int& y, int& m, int& d);
std::wstring shortName(const std::wstring& name);   // "Операционные системы" -> "ОС"

class Schedule : public std::enable_shared_from_this<Schedule> {
public:
    enum class State { None, Loading, Failed, Ready, Unknown };  // Unknown - сайт про этот день не говорит
    struct Group { std::wstring id, name; };
    struct School { const wchar_t *key, *title, *example; bool irkutsk = false; };
    static const std::vector<School>& schools();    // где умеем искать группу
    using Found = std::function<void(bool ok, std::vector<Group>)>;
    static std::shared_ptr<Schedule> get(Host& h);
    void find(const std::wstring& source, const std::wstring& query, Found done);  // поиск группы на сайте вуза по части названия
    void setGroup(const std::wstring& source, const Group& g, int sub);  // сменить и запомнить в настройках
    void setCalendar(const std::wstring& url);
    void setOwn();
    bool ready() const { return isOwn() || (isIcal() ? !calendar_.empty() : !source_.empty() && !group_.empty()); }
    bool isOwn() const { return source_ == L"own"; }
    bool isIcal() const { return source_ == L"ical"; }
    std::vector<int> subs() const;                  // какие подгруппы есть в расписании
    bool hasSubs() const { return !subs().empty(); }
    long long stale(int day) const;                 // сайт не ответил и показано старое: когда оно загружено, иначе 0
    const std::wstring& source() const { return source_; }
    void addOwn(int day, Lesson l);
    void removeOwn(int i);
    void toggleEvery(int i, int day);               // каждую неделю <-> через неделю, считая от показанной
    const std::wstring& group() const { return group_; }
    int sub() const { return sub_; }
    // Автомат: предмет уже зачтён. Отметка живёт один семестр, хранится в data/auto.txt.
    bool passed(const std::wstring& name, int day) const;
    bool passed(const Lesson& l, int day) const { return !l.exam() && passed(l.name, day); }
    void togglePassed(const std::wstring& name, int day);
    static bool sameSubject(const std::wstring& a, const std::wstring& b);   // одно и то же название, записанное по-разному
    void want(int day);                             // загрузить неделю, если её нет или она устарела
    State state(int day) const;
    std::vector<Lesson> day(int day) const;         // пары своей подгруппы
    std::vector<std::wstring> labSubjects() const;  // предметы с лабораторными из загруженных недель
    void listen(void* owner, std::function<void()> fn) { listeners_.push_back({owner, std::move(fn)}); }
    void unlisten(void* owner) { std::erase_if(listeners_, [=](auto& l) { return l.first == owner; }); }

private:
    struct Week { long long at = 0; std::wstring title; std::map<int, std::vector<Lesson>> days; };
    explicit Schedule(Host& h);
    void change();                                  // источник сменили: забыть старое
    std::wstring key() const;                       // чьё это расписание, для кэша
    void loadOwn();
    void saveOwn();
    void load();
    void save() const;
    static bool parse(const std::string& html, Week& out);
    static std::vector<Group> parseGroups(const std::string& html, std::wstring query);
    void notify();

    Host& host_;
    std::wstring source_, calendar_, group_;
    struct Own { int weekday; Lesson l; };
    std::vector<Own> own_;
    int sub_;
    std::vector<std::pair<int, std::wstring>> passed_;   // семестр и предмет
    void loadPassed();
    std::map<int, Week> weeks_;
    std::map<int, ULONGLONG> failed_;
    std::map<int, bool> loading_;
    std::vector<std::pair<void*, std::function<void()>>> listeners_;
};
