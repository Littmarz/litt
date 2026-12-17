// Разбор расписаний из разных мест: сайты на системе РУЗ, календари iCal, строка, вписанная руками.
#pragma once
#include "schedule.h"

using Days = std::map<int, std::vector<Lesson>>;

bool parseRuz(const std::string& json, Days& out);                              // неделя группы
bool parseRuzGroups(const std::string& json, std::vector<Schedule::Group>& out);
bool parseIcal(const std::string& text, int from, int to, Days& out);           // занятия с дня from по день to включительно
std::wstring cleanHtml(const std::string& raw);                                 // текст без сущностей и лишних пробелов
std::string percent(const std::wstring& s);

// Одна сессия: cookie живут, пока жив объект.
class Web {
public:
    Web();
    ~Web();
    bool get(const std::wstring& url, std::string& out, const std::string& form = {}, const wchar_t* header = nullptr);  // с form - POST
private:
    void* s_;
};

// Иркутские сайты (sites.cpp). load кладёт в out только те дни, за которые сайт ответил.
bool siteKnown(const std::wstring& key);
bool siteFind(const std::wstring& key, const std::wstring& query, std::vector<Schedule::Group>& out);
bool siteLoad(const std::wstring& key, const std::wstring& group, int monday, Days& out);

bool parseTyped(std::wstring text, Lesson& out);                                // "10:00 лаб Физика, 305"
