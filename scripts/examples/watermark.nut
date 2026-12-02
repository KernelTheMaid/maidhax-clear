::wm <- "maidhax | quirell example";
::start <- MaidHax.time();

local accent = MaidHax.color(60, 200, 255, 230);
local bg = MaidHax.color(12, 12, 16, 200);
local dim = MaidHax.color(255, 255, 255, 160);

MaidHax.onDraw(function() {
    local d = MaidHax.draw;
    local w = 260, h = 50;
    local x = 24, y = 16;

    d.rectFilled(x, y, w, h, bg);
    d.rect(x, y, w, h, 1, accent);
    d.rectFilled(x, y, 4, h, accent);

    d.text(::wm, x + 16, y + 6, 22, MaidHax.color(0, 0, 0, 160));
    d.text(::wm, x + 15, y + 5, 22, accent);

    local uptime = (MaidHax.time() - MaidHax.get("start", 0)) / 1000.0;
    d.text(format("uptime %.1fs | %.0f fps", uptime, MaidHax.fps()),
           x + 16, y + 29, 13, dim);
});

print("[example] watermark loaded\n");
