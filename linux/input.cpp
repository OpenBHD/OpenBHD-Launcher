#include "app.hpp"
namespace ob {
string *App::edit() { return focus == "game" ? &cfg.game : focus == "address" ? &cfg.host : nullptr; }
void App::click(int x, int y) try {
    dirty = true;
    for (auto hit : hits) {
        if (x < hit.x || y < hit.y || x >= hit.x + hit.w || y >= hit.y + hit.h)
            continue;
        auto id = hit.id;
        if (id.rfind("pick", 0) == 0) {
            if (popup.empty() || popup == "browse" || popup == "confirm")
                return;
            choice = stoi(id.substr(4));
            choose();
            return;
        }
        if (id.rfind("dir", 0) == 0) {
            if (popup != "browse")
                return;
            browse(folders.at(firstDir + stoi(id.substr(3))));
            return;
        }
        if (edit() && focus != id)
            save();
        focus = id;
        all = false;
        if (auto p = edit()) {
            cursor = p->size();
            return;
        }
        if (id == "list") {
            if (x >= 655 && count() > 4) {
                select((y - 256) * (count() - 1) / 135);
                return;
            }
            int row = offset + (max(0, y - 256) / 34);
            if (row >= count())
                return;
            auto now = chrono::steady_clock::now();
            bool repeat = lastRow == row && now - lastClick < chrono::milliseconds(400);
            select(row);
            lastRow = row;
            lastClick = now;
            if (repeat || (page == 1 && x < 70)) {
                lastRow = -1;
                act(page == 0 ? "mission" : page == 1 ? "toggle" : "retailJoin");
            }
            return;
        }
        act(id);
        return;
    }
    if (popup != "confirm" && popup != "crash")
        popup.clear();
} catch (const exception &e) {
    popup.clear();
    message = e.what();
    dirty = true;
}
void App::wheel(int steps) {
    dirty = true;
    if (popup == "browse") {
        dirRow = clamp(dirRow + steps, 0, max(0, int(folders.size()) - 1));
        firstDir = clamp(firstDir, max(0, dirRow - 9), dirRow);
    } else if (popup.empty())
        select(selected + steps);
    else if (popup != "confirm" && popup != "crash")
        choice = clamp(choice + steps, 0, int(choices.size()) - 1);
}
void App::key(Key k, const string &text) try {
    dirty = true;
    if (popup == "crash") {
        if (k == Key::Escape)
            act("later");
        else if (k == Key::Tab || k == Key::Right)
            focus = focus == "later" ? "discard" : focus == "discard" ? "send" : "later";
        else if (k == Key::Left)
            focus = focus == "later" ? "send" : focus == "send" ? "discard" : "later";
        else if (k == Key::Enter || k == Key::Space)
            act(focus);
        return;
    }
    if (k == Key::Escape) {
        if (!popup.empty())
            popup.clear();
        else if (edit()) {
            save();
            focus = "list";
        } else
            quit();
        return;
    }
    if (!popup.empty()) {
        if (k == Key::Up || k == Key::Down)
            wheel(k == Key::Up ? -1 : 1);
        if (popup == "browse") {
            if (k == Key::Back)
                browse(directory.parent_path());
            if (k == Key::Enter && !folders.empty())
                browse(folders.at(dirRow));
        } else if (popup != "confirm" && k == Key::Enter)
            choose();
        return;
    }
    if (k == Key::Tab) {
        if (edit())
            save();
        auto it = find_if(hits.begin(), hits.end(), [&](auto &h) { return h.id == focus; });
        if (it == hits.end() || ++it == hits.end())
            it = hits.begin();
        if (it != hits.end()) {
            focus = it->id;
            if (auto p = edit()) {
                cursor = p->size();
                all = true;
            }
        }
        return;
    }
    if (k == Key::F5) {
        act("refresh");
        return;
    }
    if (auto s = edit()) {
        cursor = min(cursor, s->size());
        if (k == Key::Enter) {
            save();
            if (focus == "address")
                act("join");
            else
                act("refresh");
            return;
        }
        if (k == Key::SelectAll) {
            all = true;
            return;
        }
        auto prev = [&] {
            auto i = cursor;
            if (i)
                i--;
            while (i && ((*s)[i] & 192) == 128)
                i--;
            return i;
        };
        auto next = [&] {
            auto i = min(cursor + 1, s->size());
            while (i < s->size() && ((*s)[i] & 192) == 128)
                i++;
            return i;
        };
        if (k == Key::Home)
            cursor = 0;
        else if (k == Key::End)
            cursor = s->size();
        else if (k == Key::Left)
            cursor = prev();
        else if (k == Key::Right)
            cursor = next();
        else if (k == Key::Back || k == Key::Delete || k == Key::Text || k == Key::Paste ||
                 k == Key::Space) {
            string insert = k == Key::Space ? " " : text;
            if (any_of(insert.begin(), insert.end(),
                       [](unsigned char c) { return c < 32 || c == 127; }))
                return;
            if ((all ? 0 : s->size()) + insert.size() > (focus == "game" ? 4096u : 64u))
                return;
            if (all) {
                s->clear();
                cursor = 0;
            } else if (k == Key::Back) {
                auto i = prev();
                s->erase(i, cursor - i);
                cursor = i;
            } else if (k == Key::Delete)
                s->erase(cursor, next() - cursor);
            if (k != Key::Back && k != Key::Delete) {
                s->insert(cursor, insert);
                cursor += insert.size();
            }
            generation++;
            changed = true;
        }
        all = false;
        return;
    }
    if (k == Key::Up || k == Key::Down || k == Key::PageUp || k == Key::PageDown) {
        focus = "list";
        wheel(k == Key::Up ? -1 : k == Key::Down ? 1 : k == Key::PageUp ? -4 : 4);
    } else if (k == Key::Home)
        select(0);
    else if (k == Key::End)
        select(count() - 1);
    else if (k == Key::Enter || k == Key::Space)
        act(focus == "list" ? (page == 0 ? "mission" : page == 1 ? "toggle" : "retailJoin") : focus);
} catch (const exception &e) {
    popup.clear();
    message = e.what();
    dirty = true;
}
} // namespace ob
