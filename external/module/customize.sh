#!/sbin/sh
# MaidHax External — Zygisk module install script.
# Magisk сам распакует модуль; здесь только проверки.

if [ "$ARCH" != "arm64" ]; then
    abort "! Только arm64-v8a поддерживается"
fi

if [ ! -f "$MODPATH/zygisk/arm64-v8a.so" ]; then
    abort "! zygisk/arm64-v8a.so не найден в модуле"
fi

ui_print ":3 MAIDOHAKUSU :3"
ui_print "Root Version"

set_perm_recursive "$MODPATH" 0 0 0755 0644

ui_print "- Установлен MaidHax External (Zygisk)"
ui_print "  Требуется включённый Zygisk в Magisk."
