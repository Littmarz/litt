// Контурные значки меню: сетка 24x24, строка пути как в SVG. Рисует их Gfx::icon(const char*, ...).
#pragma once
namespace glyph {
inline const char *drop = "M12 3c4 5 6 8 6 11a6 6 0 0 1-12 0c0-3 2-6 6-11z", *frame = "M4 5h16v14H4zM4 9h16M7 7h.01", *size = "M4 14v6h6M20 10V4h-6M4 20l7-7M20 4l-7 7",
    *screens = "M3 4h13v10H3zM8 18h13V8M6 18h3", *gear = "M4 7h9M17 7h3M4 17h3M11 17h9M15 5v4M9 15v4", *layers = "M12 3l9 5-9 5-9-5zM3 12.5l9 5 9-5M3 17l9 5 9-5",
    *tabs = "M3 7h18v12H3zM3 11h18M9 7v4M15 7v4", *music = "M9 18V6l11-2v12M9 18a3 3 0 1 1-3-3 3 3 0 0 1 3 3zM20 16a3 3 0 1 1-3-3 3 3 0 0 1 3 3z",
    *prompt = "M4 5h16v14H4zM8 10l3 2.5-3 2.5M13 15h3", *cursor = "M6 4l12 7-5.500 1.500L10 18z", *expand = "M8 4H4v4M16 4h4v4M8 20H4v-4M16 20h4v-4",
    *film = "M4 4h16v16H4zM10 9l5 3-5 3z", *windows = "M4 4h7v7H4zM13 4h7v7h-7zM4 13h7v7H4zM13 13h7v7h-7z", *clock = "M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18zM12 7v5l3.500 2",
    *battery = "M3 8h15v8H3zM21 11v2M6.500 11v2M10 11v2", *bell = "M6 16v-5a6 6 0 0 1 12 0v5l2 2H4zM10 21h4", *grid = "M4 4h6v6H4zM14 4h6v6h-6zM4 14h6v6H4zM14 14h6v6h-6z",
    *bars = "M5 10v4M9.500 6v12M14 9v6M18.500 4v16", *clip = "M8 5H5v16h14V5h-3M8 3h8v4H8zM9 12h6M9 16h4", *book = "M4 5h7v15H4zM13 5h7v15h-7z",
    *pocket = "M4 5h16v7a8 8 0 0 1-16 0zM8.500 10.500l3.500 3.500 3.500-3.500", *file = "M6 3h8l4 4v14H6zM14 3v4h4M9 12h6M9 16h6", *again = "M19 12a7 7 0 1 1-2-5l2 2M19 4v5h-5",
    *hide = "M4 4l16 16M9.500 5.500a10 10 0 0 1 11.500 6.500a12 12 0 0 1-2.500 3.500M6 7.500a12 12 0 0 0-3 4.500a10 10 0 0 0 12.500 6M10 10a3 3 0 0 0 4 4",
    *eye = "M3 12a10 10 0 0 1 18 0a10 10 0 0 1-18 0zM12 9a3 3 0 1 0 0 6 3 3 0 0 0 0-6z", *power = "M12 3v8M7 6a8 8 0 1 0 10 0", *hash = "M9 4L7 20M17 4l-2 16M4 9h16M4 15h16",
    *done = "M3 13l4 4L16 8M12 16l1 1L22 8", *trash = "M4 7h16M9 7V4h6v3M6 7l1 14h10l1-14M10 11v6M14 11v6";
}
