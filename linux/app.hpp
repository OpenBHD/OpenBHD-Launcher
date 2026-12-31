#pragma once
#include "canvas.hpp"
#include "core.hpp"
#include "desktop.hpp"
#include "retail.hpp"
#include <chrono>
#include <functional>
#include <future>
namespace ob {
class App final : public UI {
    Desktop &desktop;
    unique_ptr<Window> window;
    Canvas canvas;
    Config cfg;
    bool dirty = true, running = true, hidden = false, all = false, changed = false;
    int page = 0, selected = 1, offset = 0, generation = 0;
    size_t cursor = 0;
    string focus = "list",
           message = "Select a mission to play or host. Enter a host address to join an OpenBHD game.";
    string popup;
    bool firstFrame = true;
    string crashSummary;
    Args choices;
    int choice = 0;
    vector<retail::Mod> mods;
    vector<retail::Session> sessions;
    fs::path directory;
    vector<fs::path> folders;
    int firstDir = 0, dirRow = 0;
    map<string, pid_t> children;
    struct Hit {
        string id;
        int x, y, w, h;
    };
    vector<Hit> hits;
    chrono::steady_clock::time_point lastClick{};
    int lastRow = -1;
    using Task = function<void()>;
    future<Task> result;
    int wake = -1, signals = -1;
    void asyncJob(function<Task()> job);
    void complete();
    void launch(const string &id, Args args, Env env = {});
    void updateChildren();
    void pageTo(int next);
    int count() const;
    void select(int row);
    void browse(fs::path path);
    void setGame(const string &path);
    void act(string id);
    void retailAction(const string &id);
    void render();
    void drop(const string &id, Args items, string current);
    void choose();
    void save();
    void restore();
    string *edit();
    void button(string id, int x, int y, int w, int h, string title, bool active = false,
                bool enabled = true);
    void field(string id, int x, int y, int w, const string &text, string hint);
    void overlay();
    void click(int x, int y) override;
    void wheel(int steps) override;
    void key(Key key, const string &text) override;
    void quit() override { running = false; }

  public:
    App(Desktop &desktop, string backend, const string &game);
    ~App();
    int run(bool smoke);
};
} // namespace ob
