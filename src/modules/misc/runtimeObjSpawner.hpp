#pragma once
#include "core/module.hpp"
#include "game/il2cpp_oop.hpp"
#include "modules/misc/objLoader.hpp"
#include "ui/ImGuiFileBrowser.hpp"
#include <string>
#include <vector>

class runtimeObjSpawner : public Module {
public:
    std::string_view name()     const noexcept override { return "OBJ Spawner"; }
    std::string_view category() const noexcept override { return "Misc"; }
    int              page()     const noexcept override { return 4; }

    void onEnable()  override;
    void onTick()    override;   // пустой — всё в onGameEngineUpdate
    void onRender()  override;
    void onWindow()  override;


private:
    struct LoadedModel {
        ObjMeshData      data;
        IL2CPP::Object   mesh;
        IL2CPP::Object   texture;
        IL2CPP::Object   material;
        float            scale = 1.0f;   // NEW
        bool             failed        = false;
        bool             textureFailed = false;
    };
    struct Spawned { IL2CPP::Object gameObject; };

    std::string modelsDir =
        "/storage/emulated/0/Android/data/com.catsbit.sandbox3d/files/models/";

    std::vector<std::string>   objFiles;
    std::vector<LoadedModel>   models;
    std::vector<Spawned>       spawned;

    // ---- файловый браузер (единственный способ выбора) ----
    ImGuiFileBrowser modelBrowser{"Pick models", ImGuiFileBrowser::SelectMultiple | ImGuiFileBrowser::LockRoot};

    IL2CPP::Object whiteMaterial;

    // batch
    int    nextSpawnIdx  = 0;
    int    chunkSize     = 1;
    float  gridSpacing   = 5.0f;
    int    gridPerRow    = 8;
    bool   cookCollision = false;
    bool   running       = false;
    bool   showWindow    = false;

    // picker
    int    selectedModelIdx = 0;

    // spawn origin
    Vector3 startPos{ 0, 0, 0 };
    bool    useFixedPos = false;
    Vector3 fixedPos{ 0, 0, 0 };

    // cross-thread flags (UI -> main)
    bool pendingClear        = false;
    bool pendingLoad         = false;
    int  pendingSingleSpawn  = -1;

    void  initFiles();
    void  loadAllModels();
    void  tickSpawn();
    void  spawnOne(LoadedModel& m, int gridIndex);
    void  clearAll();

    IL2CPP::Object ensureMesh(LoadedModel& m);
    IL2CPP::Object ensureTexture(LoadedModel& m);
    IL2CPP::Object ensureMaterial(LoadedModel& m);
    IL2CPP::Object ensureWhiteMaterial();
    void dumpSceneDiagnostics();
    bool pendingDumpDiag = false;
};
