
MaidHax.onTick(function() {
    MaidHax.set("example_ticks", MaidHax.get("example_ticks", 0) + 1);
});

MaidHax.notify("[example] hello from quirell", 0);

print("[example] hello, modules:\n");
local names = MaidHax.moduleNames();
foreach (i, n in names) {
    print("  " + i + ". " + n + (MaidHax.isModuleEnabled(n) ? " [on]" : " [off]") + "\n");
}
