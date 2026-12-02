#include "default.hpp"
#include "ui/notifications/notification_manager.hpp"

ImVec4 HexToImVec4(unsigned int hexColor, float alpha = 1.0f) {
    float r = ((hexColor >> 16) & 0xFF) / 255.0f;
    float g = ((hexColor >> 8) & 0xFF) / 255.0f;
    float b = ((hexColor >> 0) & 0xFF) / 255.0f;
    return ImVec4(r, g, b, alpha);
}

void initThemes(){
    
    Theme* deflt = new Theme();
    deflt->name = "Eternity";
    deflt->accent = ImVec4(0.98f, 0.56f, 0.64f, 1.0f); 
    deflt->bg = ImVec4(0.055f, 0.055f, 0.055f, 1.0f); 
    deflt->hover = deflt->accent;
    deflt->buttons.push_back({"Test Notify", [](){
        NotificationManager::get().add("Test Notification\nПроверка <color=#7FE3A0>цветного</color> текста");
    }});
    deflt->buttons.push_back({"Test Warning", [](){
        NotificationManager::get().add("Warning Notification\nПроверка второй <color=#FFB347>типа</color>", WARNING);
    }});
    g_themes.push_back(deflt);

    
    Theme* fuka = new Theme();
    fuka->name = "Fuka(Umamusume)";
    fuka->accent = HexToImVec4(0x2550B7); 
    fuka->hover = HexToImVec4(0xC97B4F);  
    fuka->bg = HexToImVec4(0x1A1A1E);     
    fuka->notifBg = { HexToImVec4(0x20222E, 0.97f), HexToImVec4(0x332433, 0.97f) };
    g_themes.push_back(fuka);
    

    Theme* bitterCocoa = new Theme();
    bitterCocoa->name = "Love";
    bitterCocoa->accent = HexToImVec4(0xB8687B);
    bitterCocoa->hover = HexToImVec4(0xD9A88C); 
    bitterCocoa->bg = HexToImVec4(0x1A1210);     
    g_themes.push_back(bitterCocoa);
    
    Theme* cafe = new Theme();
    cafe->name = "Cafe(Umamusume)";
    cafe->accent = HexToImVec4(0xF6E78D);
    cafe->hover = HexToImVec4(0x53B59C); 
    cafe->bg = HexToImVec4(0x1F1C25);     
    g_themes.push_back(cafe);
    
    Theme* gentdonna = new Theme();
    gentdonna->name = "Gentildonna(Umamusume)";
    gentdonna->accent = HexToImVec4(0xB0394C);
    gentdonna->hover = HexToImVec4(0x88564D); 
    gentdonna->bg = HexToImVec4(0x3F3D40);     
    g_themes.push_back(gentdonna);
    
    Theme* mistral = new Theme();
    mistral->name = "Mistral";
    mistral->accent = HexToImVec4(0xDE4408);
    mistral->hover = HexToImVec4(0xF98A07); 
    mistral->bg = HexToImVec4(0x17171B);     
    g_themes.push_back(mistral);
    
    Theme* agnes = new Theme();
    agnes->name = "Mommy Agnes (Umamusume)";
    agnes->accent = HexToImVec4(0x5D3724);
    agnes->hover = HexToImVec4(0xC73B36); 
    agnes->bg = HexToImVec4(0x3B353F);     
    g_themes.push_back(agnes);
    
    
    activeTheme = deflt;
}
