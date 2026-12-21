#pragma once

/* Application ids owned by the Stern download feature. They live beside the
 * feature rather than in KikiGadgetConstants.h so the flow can be added and
 * removed without touching the shared constants; the number continues the
 * Add-game choice ids (6101-6103). The download window owns its own
 * worker messages (SternDownloadWindowDetail.h), so nothing here uses the
 * main window's WM_APP sequence. */
namespace kiki::gadget_app {

inline constexpr int kAddSternDownload = 6104;

}  // namespace kiki::gadget_app
