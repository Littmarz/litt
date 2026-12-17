// Разбор расписаний из разных мест: сайты на системе РУЗ, календари iCal, строка, вписанная руками.
#pragma once
#include "schedule.h"

using Days = std::map<int, std::vector<Lesson>>;

bool parseRuz(const std::string& json, Days& out);                              // неделя группы
bool parseRuzGroups(const std::string& json, std::vector<Schedule::Group>& out);
bool parseIcal(const std::string& text, int from, int to, Days& out);           // занятия с дня from по день to включительно
bool parseTyped(std::wstring text, Lesson& out);                                // "10:00 лаб Физика, 305"
