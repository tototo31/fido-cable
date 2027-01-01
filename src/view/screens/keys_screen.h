#pragma once

#include "base_screen.h"

#include "lvgl.h"

namespace screen {

class KeysScreen : public BaseScreen {
public:
    KeysScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);

protected:
    void build_content(lv_obj_t* content) override;

private:
    void apply_source();
    void apply_cap_indicator();
    void rebuild_list();
    void rebuild_readers();
    static void source_changed_cb(lv_observer_t* observer, lv_subject_t* subject);
    static void list_changed_cb(lv_observer_t* observer, lv_subject_t* subject);
    static void readers_changed_cb(lv_observer_t* observer, lv_subject_t* subject);

    lv_obj_t* status_{nullptr};
    lv_obj_t* list_{nullptr};
    lv_obj_t* pcsc_status_{nullptr};
    lv_obj_t* pcsc_list_{nullptr};
    lv_obj_t* cap_status_{nullptr};
    lv_obj_t* hint_{nullptr};
};

} // namespace screen
