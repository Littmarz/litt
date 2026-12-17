// Расписание ИРНИТУ: загрузка недели с сайта, разбор и кэш в data/schedule.txt. Общее для блоков "Пары" и "Лабы".
#pragma once
#include "block.h"

struct Lesson {
    int start = 0;                        // минуты от полуночи
    int sub = 0;                          // подгруппа, 0 - вся группа
    bool gone = false;                    // пара перенесена с этого места
    std::wstring name, type, room, note;
    static constexpr int kLength = 90;    // сайт длительность не пишет
    int end() const { return start + kLength; }
    bool lab() const { return type.find(L"аборатор") != std::wstring::npos; }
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
    enum class State { None, Loading, Failed, Ready };
    static std::shared_ptr<Schedule> get(Host& h);
    void want(int day);                             // загрузить неделю, если её нет или она устарела
    State state(int day) const;
    std::vector<Lesson> day(int day) const;         // пары своей подгруппы
    std::vector<std::wstring> labSubjects() const;  // предметы с лабораторными из загруженных недель
    void listen(void* owner, std::function<void()> fn) { listeners_.push_back({owner, std::move(fn)}); }
    void unlisten(void* owner) { std::erase_if(listeners_, [=](auto& l) { return l.first == owner; }); }

private:
    struct Week { long long at = 0; std::map<int, std::vector<Lesson>> days; };
    explicit Schedule(Host& h);
    void load();
    void save() const;
    static bool parse(const std::string& html, Week& out);
    static bool download(const std::wstring& path, std::string& out);

    Host& host_;
    std::wstring group_;
    int sub_;
    std::map<int, Week> weeks_;
    std::map<int, ULONGLONG> failed_;
    std::map<int, bool> loading_;
    std::vector<std::pair<void*, std::function<void()>>> listeners_;
};
