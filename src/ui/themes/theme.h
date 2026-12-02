#pragma once
#include <imgui.h>
#include <functional>
#include <string>
#include <vector>


struct ThemeButton {
  std::string label;
  std::function<void()> cb;
};

struct Theme{
  std::string name = "Default";
  
  ImVec4 accent = ImVec4(0.98f, 0.56f, 0.64f, 1.0f);;
  ImVec4 bg = ImVec4(0.055f, 0.055f, 0.055f, 1.0f);;
  ImVec4 warn = ImVec4(1.00f, 0.65f, 0.25f, 1.00f);
  ImVec4 error = ImVec4(1.00f, 0.25f, 0.25f, 1.00f);
  ImVec4 success = ImVec4(1.00f, 0.28f, 0.24f, 1.00f);
  ImVec4 info = ImVec4(0.36f, 0.105f, 0.09f, 0.97f);
  
  ImVec4 hover = accent;

  // ---- уведомления ----
  ImVec4 notifNotify  = ImVec4(1.00f, 0.28f, 0.24f, 1.00f);
  ImVec4 notifWarning = ImVec4(1.00f, 0.65f, 0.25f, 1.00f);
  ImVec4 notifError   = ImVec4(1.00f, 0.25f, 0.25f, 1.00f);
  ImVec4 notifBorder  = ImVec4(0.48f, 0.14f, 0.12f, 0.98f);
  // несколько цветов задника: 1 = сплошной, 2+ = горизонтальный градиент
  std::vector<ImVec4> notifBg = { ImVec4(0.36f, 0.105f, 0.09f, 0.97f) };

  // звук на тип уведомления (имя из SoundManager; пусто = без звука)
  std::string notifSoundNotify  = "notify";
  std::string notifSoundWarning = "warning";
  std::string notifSoundError   = "error";

  // кастомные кнопки с коллбеками (рендерятся в Setting)
  std::vector<ThemeButton> buttons;
};
