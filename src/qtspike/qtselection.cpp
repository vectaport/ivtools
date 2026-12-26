/*
 * SelectionManager within one process: the Qt counterpart of
 * IV-X11/xselection.c.  A selection this process owns is converted on
 * request, as X does; with no owner here, the text comes from the system
 * clipboard, so other programs' text can be pasted.
 */

#include <InterViews/display.h>
#include <InterViews/event.h>
#include <InterViews/selection.h>
#include <InterViews/window.h>
#include <OS/string.h>

#include <QClipboard>
#include <QGuiApplication>
#include <cstdlib>
#include <string>

#include "qtwindowrep.h"

class SelectionManagerRep {
public:
    Display* display_;
    std::string name_;
    SelectionHandler* convert_ = nil;
    SelectionHandler* lose_ = nil;
    SelectionHandler* done_ = nil;
    std::string text_;
};

static void set_handler(SelectionHandler*& slot, SelectionHandler* h) {
    Resource::ref(h);
    Resource::unref(slot);
    slot = h;
}

SelectionManager::SelectionManager(Display* d, const char* name) {
    rep_ = new SelectionManagerRep;
    rep_->display_ = d;
    rep_->name_ = name;
}

SelectionManager::SelectionManager(Display* d, const String& name) {
    rep_ = new SelectionManagerRep;
    rep_->display_ = d;
    rep_->name_.assign(name.string(), name.length());
}

SelectionManager::~SelectionManager() {
    Resource::unref(rep_->convert_);
    Resource::unref(rep_->lose_);
    Resource::unref(rep_->done_);
    delete rep_;
}

SelectionManagerRep* SelectionManager::rep() const { return rep_; }

void SelectionManager::own(
    SelectionHandler* convert, SelectionHandler* lose, SelectionHandler* done
) {
    set_handler(rep_->convert_, convert);
    set_handler(rep_->lose_, lose);
    set_handler(rep_->done_, done);
}

/* a negative length counts back from data */
void SelectionManager::put_value(const void* data, int length, int) {
    const char* s = (const char*)data;
    if (length < 0) s += length;
    rep_->text_.assign(s, std::abs(length));
}

void SelectionManager::retrieve(const String&, SelectionHandler*, SelectionHandler*) { }
void SelectionManager::get_value(String*&, void*&, int&, int&) { }

void SelectionManager::request_text(Window* w, const Event&) {
    rep_->text_.clear();
    if (rep_->convert_ != nil) {
        rep_->convert_->handle(this);
    } else {
        rep_->text_ = QGuiApplication::clipboard()->text().toLatin1().toStdString();
    }
    if (w->rep()->widget_ != nullptr) w->rep()->widget_->notify_selection(qt_event_handling());
}

boolean SelectionManager::requested_text(Window*, CopyString& text) {
    text = String(rep_->text_.data(), int(rep_->text_.length()));
    return !rep_->text_.empty();
}

SelectionHandler::SelectionHandler() { }
SelectionHandler::~SelectionHandler() { }

/* Display's side: one manager per selection name */

SelectionManager* Display::primary_selection() { return find_selection("PRIMARY"); }
SelectionManager* Display::secondary_selection() { return find_selection("SECONDARY"); }
SelectionManager* Display::clipboard_selection() { return find_selection("CLIPBOARD"); }

SelectionManager* Display::find_selection(const char* name) {
    std::vector<SelectionManager*>& list = rep()->selections_;
    for (SelectionManager* s : list) {
        if (s->rep()->name_ == name) return s;
    }
    SelectionManager* s = new SelectionManager(this, name);
    Resource::ref(s);
    list.push_back(s);
    return s;
}

SelectionManager* Display::find_selection(const String& name) {
    return find_selection(std::string(name.string(), name.length()).c_str());
}
