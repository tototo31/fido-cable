#pragma once

#include "base_screen.h"

#include "lvgl.h"

namespace screen {

class KeyDetailScreen : public BaseScreen {
public:
    KeyDetailScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);

protected:
    void build_content(lv_obj_t* content) override;

private:
    static void scroll_changed_cb(lv_observer_t* observer, lv_subject_t* subject);
    static void detail_changed_cb(lv_observer_t* observer, lv_subject_t* subject);

    lv_obj_t* scroll_{nullptr};
};

} // namespace screen
