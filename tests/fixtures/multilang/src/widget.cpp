#include <string>
#include <vector>
#include "widget.hpp"

namespace ui {

class Widget {
public:
    Widget(const std::string& name) : name_(name) {}

    void render() {
        draw(name_);
    }

private:
    std::string name_;
    void draw(const std::string& text) {}
};

struct Point {
    int x, y;
};

enum class Color { Red, Green, Blue };

} // namespace ui

void init_widgets() {
    ui::Widget w("button");
    w.render();
}
