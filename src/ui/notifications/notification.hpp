#pragma once
#include <string>
#include <imgui.h>

enum NotificationType {
    NOTIFY,
    WARNING,
    ERROR
};

enum NotificationMode {
    MODE_QUEUE,   // по одному
    MODE_STACK    // стопкой
};

enum NotificationPosition {
    POS_CENTER,
    POS_TOP_RIGHT
};

struct Notification {
    std::string text;
    NotificationType type;
    ImVec4 color;
    double startTime;
    float duration;
    float fadeInTime;
    float fadeOutTime;
};
