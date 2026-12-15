#pragma once

#include "base_screen.h"

#include <array>

namespace screen {

class SessionScreen : public BaseScreen {
public:
    SessionScreen(viewmodel::BaseViewModel& view_model, app::AssetManager& assets);

protected:
    void build_content(lv_obj_t* content) override;

private:
    static void refresh_cb(lv_observer_t* observer, lv_subject_t* subject);
    void refresh();

    lv_obj_t* flow_badge_{nullptr};
    lv_obj_t* state_label_{nullptr};
    lv_obj_t* track_{nullptr};
    lv_obj_t* track_fill_{nullptr};
    std::array<lv_obj_t*, 5> dots_{};
    std::array<lv_obj_t*, 5> captions_{};
    lv_obj_t* status_{nullptr};
    lv_obj_t* pin_card_{nullptr};
    lv_obj_t* pin_caption_{nullptr};
    lv_obj_t* pin_count_{nullptr};
    std::array<lv_obj_t*, 8> pin_pips_{};
};

} // namespace screen
