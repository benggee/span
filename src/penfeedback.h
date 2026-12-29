#pragma once

class QWindow;

namespace PenFeedback {
// Disables Windows' tablet pen waves and press-and-hold feedback for this
// window only. It does not change the user's global Windows or Wacom settings.
bool suppressForWindow(QWindow *window);
bool isSuppressedForWindow(QWindow *window);
}
