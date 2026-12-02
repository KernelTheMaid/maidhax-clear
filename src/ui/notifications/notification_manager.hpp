#pragma once
#include "ui/notifications/notification.hpp"
#include <vector>
#include <string>
#include <mutex>

class NotificationManager {
public:
    static NotificationManager& get();

    void add(const std::string& text,
             NotificationType type = NOTIFY,
             float duration = 3.0f);

    // Рендерит все активные. Вызывать с активным ImGui-контекстом,
    // ПОСЛЕ меню, чтобы нотификации были поверх.
    void render();

    void setMode(NotificationMode m)         { mode_ = m; }
    void setPosition(NotificationPosition p) { position_ = p; }
    NotificationMode mode() const            { return mode_; }
    NotificationPosition position() const    { return position_; }

    void clear();

    // звук при add() (имя звука берётся из темы)
    bool playSounds = true;

    // Цвета для типов (fallback; при активной теме берутся из Theme)
    ImVec4 colorNotify  = ImVec4(1.00f, 0.28f, 0.24f, 1.00f);
    ImVec4 colorWarning = ImVec4(1.00f, 0.65f, 0.25f, 1.00f);
    ImVec4 colorError   = ImVec4(1.00f, 0.25f, 0.25f, 1.00f);

    ImVec4 background   = ImVec4(0.36f, 0.105f, 0.09f, 0.97f);
    ImVec4 border       = ImVec4(0.48f, 0.14f, 0.12f, 0.98f);

private:
    NotificationManager() = default;
    NotificationManager(const NotificationManager&) = delete;
    NotificationManager& operator=(const NotificationManager&) = delete;

    ImVec4 colorForType(NotificationType t) const;

    // добавление может прилететь из любого потока (auth-тред, хуки),
    // render() — каждый кадр из render-треда
    std::vector<Notification> notifications_;
    mutable std::recursive_mutex m_;
    NotificationMode mode_ = MODE_STACK;
    NotificationPosition position_ = POS_CENTER;
};
