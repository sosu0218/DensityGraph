// DensityGraph v1.0.0 — ノーツ密度グラフ表示 mod (完成版)
//
// やること:
//   曲が始まる時に譜面のノーツ一覧 (IReadonlyBeatmapData) を受け取って、
//   1秒ごとのノーツ数を数え、グラフ画像を作って画面下の横長パネルに出す。
//   曲の進行に合わせてカーソル (縦線) が左から右へ動く。
//   パネルの位置・傾き・大きさは設定画面 (設定 → Mod Settings →
//   DensityGraph) のスライダーで変えられて、config.txt に保存されるので
//   再起動しても残る。診断用のテキストファイルは出さない
//   (v1.0.0 で density.txt / loaded.txt 等を全廃。ログは logcat のみ)。
//
// 仕組み (2026-12-12 調査メモ ~/workspace/density-graph/RESEARCH.md):
//   - 既存の SongChartVisualizer が Qounters++ と競合する原因は、グラフ画面を
//     ゲームの HUD の中に入れていること。Qounters++ が HUD 内を一括無効化するので
//     グラフも消える。ぼくらの版はパネルを HUD の中に入れず、シーン直下に置く。
//     (SetParent は一切しない。これが競合回避の要。)
//   - 譜面データの受け取りは Lapiz (Zenject の補助ライブラリ) 経由。フックは使わない。
//   - 毎フレームの処理はカーソルの位置を1つ動かすだけ。シーン検索はしない
//     (フリーズ対策は LiveBoard からの約束)。
//   - SongChartVisualizer / Qounters++ にはライセンスが無いので、コードは自作。
//     ここで使っているのは公開ライブラリ (BSML / Lapiz / custom-types /
//     bs-cordl) の API と、一般的な方法だけ。
//
// 実機確認済み:
//   - v0.1.0 (2026-12-13): Zenject のコンストラクタ注入と譜面データ読み取りが
//     Qounters++ 併用で動いた。ノーツ判定は実クラス判定が必要
//     (subtype 判定では壁 ObstacleData 等が混入する)。
//   - v0.2.1 (2026-12-13): グラフパネル+進行カーソル表示、設定スライダー、
//     Qounters++ 併用が実機で動作確認済み。画像は BSML::Lite::CreateRawImage
//     ではなく素の Unity API (GameObject + AddComponent<RawImage>) で作ること
//     (前者は曲シーンで例外が出た)。UnityW は fake-null で例外を投げるので
//     生存確認してから触る。作成手順はステップごとにガードし、1つの失敗で
//     全部が消えないようにする。
//   - BSML の設定メニューはゲームの設定画面内の Mod Settings 一覧に出る。
//     late_load で BSML::Init() + RegisterSettingsMenu する形で登録できる。
//
// ライブラリ API の要点 (実ヘッダー確認済み):
//   - Lapiz 0.2.23: include は "lapiz/shared/zenject/Location.hpp" と
//     "lapiz/shared/zenject/Zenjector.hpp"、名前空間 Lapiz::Zenject、
//     マルチは Location::Multi。Zenjector.hpp の前に
//     scotland2/shared/loader.hpp と MOD_ID / VERSION マクロが要る。
//   - custom-types 0.18.4: "custom-types/shared/macros.hpp" /
//     "custom-types/shared/register.hpp"、
//     DECLARE_CLASS_CODEGEN_INTERFACES / DECLARE_OVERRIDE_METHOD_MATCH
//   - BSML 0.4.55: "bsml/shared/BSML.hpp"、
//     "bsml/shared/BSML/FloatingScreen/FloatingScreen.hpp"、
//     FloatingScreen::CreateFloatingScreen(screenSize, createHandle,
//     position, rotation, curvatureRadius, hasBackground)
//   - bs-cordl 4008: IReadonlyBeatmapData::get_allBeatmapDataItems()、
//     AudioTimeSyncController::get_songLength() / get_songTime()、
//     Texture2D::New_ctor / SetPixels / Apply、Zenject::ITickable::Tick()

#include "scotland2/shared/modloader.h"

#include <android/log.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <typeinfo>
#include <vector>

#include "beatsaber-hook/shared/utils/il2cpp-functions.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-type-check.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-utils-exceptions.hpp"

#include "custom-types/shared/macros.hpp"
#include "custom-types/shared/register.hpp"

// Lapiz の Zenjector.hpp は modloader::ModInfo (scotland2) と
// MOD_ID / VERSION マクロ (Get() のデフォルト引数) を前提にしている。
// マクロは Lapiz のヘッダーを読む間だけ定義して、後で消す
// (VERSION という名前が他のヘッダーと衝突しないように)。
#include "scotland2/shared/loader.hpp"
#ifndef MOD_ID
#define MOD_ID "densitygraph"
#endif
#ifndef VERSION
#define VERSION "1.0.0"
#endif
#include "lapiz/shared/zenject/Location.hpp"
#include "lapiz/shared/zenject/Zenjector.hpp"
#undef MOD_ID
#undef VERSION

#include "bsml/shared/BSML.hpp"
#include "bsml/shared/BSML/FloatingScreen/FloatingScreen.hpp"

#include "GlobalNamespace/AudioTimeSyncController.hpp"
#include "GlobalNamespace/BeatmapDataItem.hpp"
#include "GlobalNamespace/IReadonlyBeatmapData.hpp"
#include "GlobalNamespace/NoteData.hpp"
#include "System/Collections/Generic/LinkedListNode_1.hpp"
#include "System/Collections/Generic/LinkedList_1.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/FilterMode.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Quaternion.hpp"
#include "UnityEngine/RectTransform.hpp"
#include "UnityEngine/Texture2D.hpp"
#include "UnityEngine/TextureFormat.hpp"
#include "UnityEngine/TextureWrapMode.hpp"
#include "UnityEngine/UI/RawImage.hpp"
#include "UnityEngine/Vector2.hpp"
#include "UnityEngine/Vector3.hpp"
#include "Zenject/DiContainer.hpp"
#include "Zenject/FromBinderNonGeneric.hpp"
#include "Zenject/IInitializable.hpp"
#include "Zenject/ITickable.hpp"

// DG_ID / DG_VERSION は CMakeLists.txt から渡される。
// (ID という名前は fmt のヘッダーと衝突するので使わない)
#ifndef DG_ID
#define DG_ID "densitygraph"
#endif
#ifndef DG_VERSION
#define DG_VERSION "1.0.0"
#endif

namespace {

// ---------------------------------------------------------------------------
// ログ (Android の logcat に出す。paper2 は使わない)
// ---------------------------------------------------------------------------
void dgLog(const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    __android_log_print(ANDROID_LOG_INFO, "DensityGraph", "%s", buf);
}

// ---------------------------------------------------------------------------
// 設定ファイルの場所 (これだけが書き出すファイル。スライダー設定の保存用)
// ---------------------------------------------------------------------------
const char* kOutDir = "/sdcard/ModData/com.beatgames.beatsaber/Mods/densitygraph";
const char* kConfigFile = "/sdcard/ModData/com.beatgames.beatsaber/Mods/densitygraph/config.txt";

// std::string のまま logcat に出す (診断はファイルではなくログだけ)。
void dgLogLine(const std::string& line) {
    dgLog("%s", line.c_str());
}

// ---------------------------------------------------------------------------
// 例外の中身をログに残すための道具
// ---------------------------------------------------------------------------
// catch の中から呼ぶこと。飛んでくる例外の種類は主に3つ:
//   - il2cpp の管理例外: Il2CppExceptionWrapper (ExceptionToString で読める)
//   - beatsaber-hook 経由の呼び出し失敗: RunMethodException (what() に中身)
//   - UnityW の NullException など: std::exception 派生 (what() に中身)
std::string describeException() {
    try {
        throw;
    } catch (Il2CppExceptionWrapper& wrapper) {
        return "il2cpp例外: " + il2cpp_utils::ExceptionToString(wrapper.ex);
    } catch (il2cpp_utils::RunMethodException& e) {
        return std::string("RunMethod例外: ") + e.what();
    } catch (std::exception& e) {
        return std::string("C++例外(") + typeid(e).name() + "): " + e.what();
    } catch (...) {
        return "不明な例外";
    }
}

// 1ステップだけ実行し、失敗したら例外の中身をログに残して false を返す。
// 作成手順をステップごとに分けておくと、1つの失敗で全部が消えることを防げる。
template <typename F>
bool guardedStep(const char* stepName, F&& fn) {
    try {
        fn();
        return true;
    } catch (...) {
        dgLogLine(std::string("graph: ") + stepName + " で失敗: " + describeException());
        return false;
    }
}

// ---------------------------------------------------------------------------
// 設定 (パネルの位置・傾き・大きさ)。config.txt に key=value で保存する。
// 依存ライブラリを増やさないため自前で読み書きする (項目は6つだけ)。
// ---------------------------------------------------------------------------
struct Config {
    bool showGraph = true;
    float posX = 0.0f;    // 左右 (m)。0 = 真ん中
    float posY = -0.9f;   // 上下 (m)。マイナス = 下
    float posZ = 2.2f;    // 前方への距離 (m)
    float tiltDeg = 35.0f;  // 上向きの傾き (度)
    float scale = 1.0f;   // パネルの大きさの倍率
};

Config g_config;

// パネルの基準サイズ (BSML FloatingScreen の screenSize 単位)。
// 横長の帯になる想定。実際の見た目は実機で確認して調整する。
const float kBaseWidth = 160.0f;
const float kBaseHeight = 36.0f;

void saveConfig() {
    std::error_code ec;
    std::filesystem::create_directories(kOutDir, ec);
    std::ostringstream out;
    out << "showGraph=" << (g_config.showGraph ? 1 : 0) << "\n";
    out << "posX=" << g_config.posX << "\n";
    out << "posY=" << g_config.posY << "\n";
    out << "posZ=" << g_config.posZ << "\n";
    out << "tiltDeg=" << g_config.tiltDeg << "\n";
    out << "scale=" << g_config.scale << "\n";
    std::ofstream file(kConfigFile, std::ios::trunc);
    file << out.str();
}

void loadConfig() {
    std::ifstream in(kConfigFile);
    if (!in) return;  // 無ければ初期値のまま
    std::string line;
    while (std::getline(in, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = line.substr(0, eq);
        float value = 0.0f;
        try {
            value = std::stof(line.substr(eq + 1));
        } catch (...) {
            continue;
        }
        if (key == "showGraph") g_config.showGraph = value != 0.0f;
        else if (key == "posX") g_config.posX = value;
        else if (key == "posY") g_config.posY = value;
        else if (key == "posZ") g_config.posZ = value;
        else if (key == "tiltDeg") g_config.tiltDeg = value;
        else if (key == "scale") g_config.scale = value;
    }
    // 変な値が入っていても画面が飛んでいかないよう範囲を絞る。
    g_config.posX = std::clamp(g_config.posX, -2.0f, 2.0f);
    g_config.posY = std::clamp(g_config.posY, -2.0f, 1.0f);
    g_config.posZ = std::clamp(g_config.posZ, 0.5f, 5.0f);
    g_config.tiltDeg = std::clamp(g_config.tiltDeg, -20.0f, 80.0f);
    g_config.scale = std::clamp(g_config.scale, 0.3f, 3.0f);
}

// 今出ているパネル (曲シーンの中だけ生きている)。設定変更を即反映するため保持。
// シーンが変わると Unity 側で消えるので、使う前に UnityW で生存確認する。
BSML::FloatingScreen* g_screen = nullptr;

void applyScreenTransform() {
    UnityW<BSML::FloatingScreen> screen(g_screen);
    if (!screen) return;
    screen->set_ScreenSize(UnityEngine::Vector2(kBaseWidth * g_config.scale,
                                                kBaseHeight * g_config.scale));
    screen->set_ScreenPosition(
        UnityEngine::Vector3(g_config.posX, g_config.posY, g_config.posZ));
    screen->set_ScreenRotation(UnityEngine::Quaternion::Euler(g_config.tiltDeg, 0.0f, 0.0f));
}

// ---------------------------------------------------------------------------
// 密度の計算 (曲開始時に1回だけ呼ばれる)
// ---------------------------------------------------------------------------

struct DensityResult {
    bool ok = false;
    std::vector<int> perSecond;  // 1秒ごとのノーツ数 (ボム除く)
    float songLength = -1.0f;
    double averageNps = 0.0;
    int peakPerSecond = 0;
};

DensityResult computeDensity(GlobalNamespace::IReadonlyBeatmapData* beatmapData,
                             GlobalNamespace::AudioTimeSyncController* audioSync) {
    DensityResult result;
    if (!beatmapData) {
        dgLog("density: beatmapData が null だった");
        return result;
    }

    float songLength = audioSync ? audioSync->get_songLength() : -1.0f;
    result.songLength = songLength;

    auto* items = beatmapData->get_allBeatmapDataItems();
    if (!items) {
        dgLog("density: allBeatmapDataItems が null だった");
        return result;
    }

    // 実クラス判定用のクラス情報。subtype ではノーツだけに絞れない
    // (壁やアーク/チェーンが混入する) ので、クラスそのもので分ける。
    Il2CppClass* noteClass = classof(GlobalNamespace::NoteData*);

    std::vector<float> noteTimes;  // ボム以外のノーツの時刻 (秒)
    for (auto* node = items->get_First(); node != nullptr; node = node->get_Next()) {
        auto* item = node->get_Value();
        if (!item) continue;
        if (static_cast<int32_t>(item->get_type()) == 1) continue;  // BeatmapEvent
        Il2CppClass* itemClass = reinterpret_cast<Il2CppObject*>(item)->klass;
        if (!il2cpp_functions::class_is_assignable_from(noteClass, itemClass)) continue;
        auto* note = static_cast<GlobalNamespace::NoteData*>(item);
        if (static_cast<int32_t>(note->get_gameplayType()) == 1) continue;  // Bomb は密度に入れない
        noteTimes.push_back(item->get_time());
    }

    std::sort(noteTimes.begin(), noteTimes.end());

    float lastTime = noteTimes.empty() ? 0.0f : noteTimes.back();
    double span = songLength > 0 ? songLength : lastTime;
    if (span > 0 && !noteTimes.empty()) {
        result.averageNps = static_cast<double>(noteTimes.size()) / span;
    }

    // 1秒ごとのノーツ数 (グラフの元データ)
    int bucketCount = static_cast<int>(std::ceil(std::max(span, static_cast<double>(lastTime)))) + 1;
    if (bucketCount < 1) bucketCount = 1;
    result.perSecond.assign(bucketCount, 0);
    for (float t : noteTimes) {
        int idx = static_cast<int>(std::floor(t));
        if (idx < 0) idx = 0;
        if (idx >= bucketCount) idx = bucketCount - 1;
        result.perSecond[idx]++;
    }
    result.peakPerSecond = *std::max_element(result.perSecond.begin(), result.perSecond.end());

    dgLog("density: notes=%zu songLength=%g averageNps=%g peak=%d",
          noteTimes.size(), songLength, result.averageNps, result.peakPerSecond);

    result.ok = !noteTimes.empty();
    return result;
}

// ---------------------------------------------------------------------------
// グラフ画像を作る (曲開始時に1回だけ)
// ---------------------------------------------------------------------------
UnityEngine::Texture2D* makeGraphTexture(const DensityResult& density) {
    const int width = 1024;
    const int height = 128;

    UnityEngine::Texture2D* texture = nullptr;
    bool ctorOk = guardedStep("テクスチャ作成", [&] {
        texture = UnityEngine::Texture2D::New_ctor(
            width, height, UnityEngine::TextureFormat::RGBA32, false);
        if (texture) {
            texture->set_wrapMode(UnityEngine::TextureWrapMode::Clamp);
            texture->set_filterMode(UnityEngine::FilterMode::Bilinear);
        }
    });
    if (!ctorOk) return nullptr;
    if (!texture) {
        dgLogLine("graph: テクスチャ作成が null を返した");
        return nullptr;
    }

    const UnityEngine::Color background(0.04f, 0.04f, 0.07f, 0.78f);
    const UnityEngine::Color bar(0.23f, 0.63f, 1.0f, 0.95f);
    const UnityEngine::Color averageLine(1.0f, 0.82f, 0.25f, 0.95f);

    ArrayW<UnityEngine::Color> pixels;
    bool pixelsOk = guardedStep("ピクセル配列の用意", [&] {
        pixels = ArrayW<UnityEngine::Color>(width * height);
        for (int i = 0; i < width * height; i++) pixels[i] = background;

        int buckets = static_cast<int>(density.perSecond.size());
        int peak = std::max(density.peakPerSecond, 1);
        // 上に少し余白を残して棒を描く (下が y=0)。
        const float usableHeight = height * 0.92f;
        for (int x = 0; x < width; x++) {
            int bucket = buckets > 0 ? (x * buckets) / width : 0;
            if (bucket >= buckets) bucket = buckets - 1;
            int count = buckets > 0 ? density.perSecond[bucket] : 0;
            int barHeight = static_cast<int>(usableHeight * count / peak);
            for (int y = 0; y < barHeight; y++) {
                pixels[y * width + x] = bar;
            }
        }
        // 平均の線 (2px)
        int avgY = static_cast<int>(usableHeight * density.averageNps / peak);
        for (int dy = 0; dy < 2; dy++) {
            int y = avgY + dy;
            if (y < 0 || y >= height) continue;
            for (int x = 0; x < width; x++) pixels[y * width + x] = averageLine;
        }
    });
    if (!pixelsOk) return nullptr;

    bool applyOk = guardedStep("テクスチャへの書き込み(SetPixels/Apply)", [&] {
        texture->SetPixels(pixels);
        texture->Apply();
    });
    if (!applyOk) return nullptr;

    dgLogLine("graph: グラフ画像を作ったよ");
    return texture;
}

UnityEngine::Texture2D* makeSolidTexture() {
    UnityEngine::Texture2D* texture = nullptr;
    bool ok = guardedStep("単色テクスチャ作成", [&] {
        texture = UnityEngine::Texture2D::New_ctor(
            1, 1, UnityEngine::TextureFormat::RGBA32, false);
        if (!texture) return;
        ArrayW<UnityEngine::Color> pixels(1);
        pixels[0] = UnityEngine::Color(1.0f, 1.0f, 1.0f, 1.0f);
        texture->SetPixels(pixels);
        texture->Apply();
    });
    // 失敗しても nullptr を返すだけ。RawImage はテクスチャ無しでも
    // 色だけの四角として描かれるので、カーソル表示は続行できる。
    return ok ? texture : nullptr;
}

// RawImage を素の Unity API で作ってパネルの子にする。
// v0.2.0 で使った BSML::Lite::CreateRawImage は BSML のタグ生成機構を
// 通る大きな関数で、曲シーンで例外が出た疑いがあるため使わない。
UnityEngine::UI::RawImage* createRawImageDirect(UnityEngine::RectTransform* parent,
                                                UnityEngine::Texture* texture,
                                                const char* name) {
    auto* gameObject = UnityEngine::GameObject::New_ctor(name);
    if (!gameObject) return nullptr;
    auto* image = gameObject->AddComponent<UnityEngine::UI::RawImage*>();
    if (!image) return nullptr;
    if (texture) image->set_texture(texture);
    image->set_raycastTarget(false);  // ポインターを遮らない
    auto transform = gameObject->get_transform();
    if (!transform) return nullptr;
    transform->SetParent(parent, false);
    return image;
}

// パネルとグラフとカーソルを作る。カーソルの RectTransform を返す (失敗時 nullptr)。
// パネル自体はシーン直下に置く (HUD の中に入れないことが競合回避の要)。
// グラフ画像とカーソルはパネルの子にするだけなので問題ない。
UnityEngine::RectTransform* createGraphScreen(const DensityResult& density) {
    // 手順ごとにガードする。1つ失敗しても、残りはできるだけ続ける。
    BSML::FloatingScreen* screen = nullptr;
    bool screenOk = guardedStep("パネル(FloatingScreen)作成", [&] {
        screen = BSML::FloatingScreen::CreateFloatingScreen(
            UnityEngine::Vector2(kBaseWidth * g_config.scale, kBaseHeight * g_config.scale),
            false,  // 取っ手は作らない (位置調整は設定スライダーでやる)
            UnityEngine::Vector3(g_config.posX, g_config.posY, g_config.posZ),
            UnityEngine::Quaternion::Euler(g_config.tiltDeg, 0.0f, 0.0f),
            0.0f,   // 曲げない
            false); // 背景は付けない (グラフ画像自体に背景色がある)
    });
    if (!screenOk || !screen) {
        if (screenOk) dgLogLine("graph: FloatingScreen が null だった");
        return nullptr;
    }
    g_screen = screen;

    UnityEngine::RectTransform* rect = nullptr;
    guardedStep("パネルのRectTransform取得", [&] {
        rect = screen->get_rectTransform();
        if (rect) {
            auto sizeDelta = rect->get_sizeDelta();
            std::ostringstream log;
            log << "graph: screen created rectSizeDelta=" << sizeDelta.x << "x" << sizeDelta.y
                << " pos=(" << g_config.posX << "," << g_config.posY << "," << g_config.posZ << ")"
                << " tilt=" << g_config.tiltDeg << " scale=" << g_config.scale;
            dgLogLine(log.str());
        }
    });
    if (!rect) {
        dgLogLine("graph: パネルのRectTransformが取れなかった");
        return nullptr;
    }

    // グラフ画像: パネル全面に引き伸ばす (アンカー 0..1)。
    // テクスチャ作成に失敗しても、色だけのパネルは出す
    // (表示経路が生きているか切り分けられるように)。
    UnityEngine::Texture2D* graphTexture = makeGraphTexture(density);
    UnityEngine::UI::RawImage* graphImage = nullptr;
    bool imageOk = guardedStep("グラフ画像の配置", [&] {
        graphImage = createRawImageDirect(rect, graphTexture, "DensityGraphImage");
        if (!graphImage) return;
        if (!graphTexture) {
            graphImage->set_color(UnityEngine::Color(0.04f, 0.04f, 0.07f, 0.78f));
        }
        // UnityW は fake-null だと operator-> が例外を投げるので生存確認する。
        auto imageRect = graphImage->get_rectTransform();
        if (imageRect) {
            imageRect->set_anchorMin(UnityEngine::Vector2(0.0f, 0.0f));
            imageRect->set_anchorMax(UnityEngine::Vector2(1.0f, 1.0f));
            imageRect->set_anchoredPosition(UnityEngine::Vector2(0.0f, 0.0f));
            imageRect->set_sizeDelta(UnityEngine::Vector2(0.0f, 0.0f));
        } else {
            dgLogLine("graph: グラフ画像のRectTransformが無い (fake-null)");
        }
    });
    if (!imageOk || !graphImage) {
        if (imageOk) dgLogLine("graph: グラフ画像が作れなかった");
        return nullptr;
    }
    dgLogLine("graph: グラフ画像を置いたよ");

    // カーソル: 細い縦線。アンカーの x を進行割合に合わせて動かすので、
    // パネルの実サイズが分からなくても位置が合う。
    // カーソル作成に失敗してもグラフ自体は残す。
    UnityEngine::RectTransform* cursorRect = nullptr;
    bool cursorOk = guardedStep("カーソル作成", [&] {
        auto* cursorImage = createRawImageDirect(rect, makeSolidTexture(), "DensityGraphCursor");
        if (!cursorImage) return;
        cursorImage->set_color(UnityEngine::Color(1.0f, 0.31f, 0.62f, 1.0f));
        auto cursorRectW = cursorImage->get_rectTransform();
        if (!cursorRectW) {
            dgLogLine("graph: カーソルのRectTransformが無い (fake-null)");
            return;
        }
        cursorRectW->set_anchorMin(UnityEngine::Vector2(0.0f, 0.0f));
        cursorRectW->set_anchorMax(UnityEngine::Vector2(0.0f, 1.0f));
        cursorRectW->set_pivot(UnityEngine::Vector2(0.5f, 0.5f));
        cursorRectW->set_anchoredPosition(UnityEngine::Vector2(0.0f, 0.0f));
        cursorRectW->set_sizeDelta(UnityEngine::Vector2(1.2f, 0.0f));
        cursorRect = cursorRectW;
    });
    if (!cursorOk || !cursorRect) {
        dgLogLine("graph: カーソルなしでグラフだけ表示するよ");
    }

    dgLogLine("graph: パネル表示したよ");
    return cursorRect;
}

// ---------------------------------------------------------------------------
// 設定画面 (BSML settings menu)。ラベルは英語にする
// (Beat Saber のフォントに日本語グリフが無いため)。
// ---------------------------------------------------------------------------
void onSettingsActivate(HMUI::ViewController* viewController, bool firstActivation,
                        bool /*addedToHierarchy*/, bool /*screenSystemEnabling*/) {
    // 設定画面が開かれたらログに残す。
    dgLogLine(std::string("settings: DidActivate first=") +
                 (firstActivation ? "1" : "0"));
    if (!firstActivation || !viewController) return;
    try {
        auto* container = BSML::Lite::CreateScrollableSettingsContainer(
            viewController->get_rectTransform());
        if (!container) return;

        BSML::Lite::CreateText(container, "DensityGraph - graph panel position", 5.0f);

        BSML::Lite::CreateToggle(container, "Show graph", g_config.showGraph,
                                 [](bool value) {
                                     g_config.showGraph = value;
                                     saveConfig();
                                 });

        auto addSlider = [container](const char* label, float increment, float current,
                                     float minValue, float maxValue,
                                     std::function<void(float)> onChange) {
            BSML::Lite::CreateSliderSetting(container, label, increment, current,
                                            minValue, maxValue, std::move(onChange));
        };

        addSlider("Position X (left/right)", 0.05f, g_config.posX, -1.5f, 1.5f,
                  [](float value) {
                      g_config.posX = value;
                      saveConfig();
                      applyScreenTransform();
                  });
        addSlider("Position Y (down/up)", 0.05f, g_config.posY, -1.5f, 0.5f,
                  [](float value) {
                      g_config.posY = value;
                      saveConfig();
                      applyScreenTransform();
                  });
        addSlider("Position Z (distance)", 0.05f, g_config.posZ, 1.0f, 4.0f,
                  [](float value) {
                      g_config.posZ = value;
                      saveConfig();
                      applyScreenTransform();
                  });
        addSlider("Tilt (degrees)", 1.0f, g_config.tiltDeg, 0.0f, 70.0f,
                  [](float value) {
                      g_config.tiltDeg = value;
                      saveConfig();
                      applyScreenTransform();
                  });
        addSlider("Scale", 0.05f, g_config.scale, 0.5f, 2.0f,
                  [](float value) {
                      g_config.scale = value;
                      saveConfig();
                      applyScreenTransform();
                  });

        dgLogLine("settings: 設定画面を作ったよ");
    } catch (...) {
        dgLogLine("settings: 設定画面の作成で失敗: " + describeException());
    }
}

}  // namespace

// ---------------------------------------------------------------------------
// 曲開始時に Zenject から呼ばれる受け取り役 + 毎フレームのカーソル移動
// ---------------------------------------------------------------------------
// IInitializable::Initialize() は曲開始時に1回、ITickable::Tick() は毎フレーム。
// Tick でやるのはカーソルのアンカーを1つ動かすだけ (フリーズ対策)。
DECLARE_CLASS_CODEGEN_INTERFACES(DensityGraph, DensityProbe, Il2CppObject,
                                 Zenject::IInitializable*, Zenject::ITickable*) {
    DECLARE_INSTANCE_FIELD(GlobalNamespace::IReadonlyBeatmapData*, beatmapData);
    DECLARE_INSTANCE_FIELD(GlobalNamespace::AudioTimeSyncController*, audioSync);
    DECLARE_INSTANCE_FIELD(UnityEngine::RectTransform*, cursorRect);
    DECLARE_INSTANCE_FIELD(float, songLength);
    DECLARE_INSTANCE_FIELD(bool, tickFailed);
    DECLARE_CTOR(ctor, GlobalNamespace::IReadonlyBeatmapData* data,
                 GlobalNamespace::AudioTimeSyncController* sync);
    DECLARE_OVERRIDE_METHOD_MATCH(void, Initialize, &Zenject::IInitializable::Initialize);
    DECLARE_OVERRIDE_METHOD_MATCH(void, Tick, &Zenject::ITickable::Tick);
};

DEFINE_TYPE(DensityGraph, DensityProbe);

void DensityGraph::DensityProbe::ctor(GlobalNamespace::IReadonlyBeatmapData* data,
                                      GlobalNamespace::AudioTimeSyncController* sync) {
    beatmapData = data;
    audioSync = sync;
    cursorRect = nullptr;
    songLength = -1.0f;
    tickFailed = false;
}

void DensityGraph::DensityProbe::Initialize() {
    dgLogLine("probe: Initialize が呼ばれたよ (曲開始)");
    try {
        loadConfig();  // 設定画面で変えた位置を曲ごとに読み直す (1回だけの軽い処理)
        DensityResult density = computeDensity(beatmapData, audioSync);
        songLength = density.songLength;
        if (density.ok && g_config.showGraph) {
            cursorRect = createGraphScreen(density);
        } else if (!g_config.showGraph) {
            dgLogLine("graph: 設定で非表示になっているよ");
        }
    } catch (...) {
        dgLogLine("density: 計算/表示中に例外が出た: " + describeException());
    }
}

void DensityGraph::DensityProbe::Tick() {
    if (tickFailed || !cursorRect || !audioSync || songLength <= 0.0f) return;
    try {
        UnityW<UnityEngine::RectTransform> cursor(cursorRect);
        if (!cursor) return;  // シーンが変わって消えたら何もしない
        float fraction = std::clamp(audioSync->get_songTime() / songLength, 0.0f, 1.0f);
        cursor->set_anchorMin(UnityEngine::Vector2(fraction, 0.0f));
        cursor->set_anchorMax(UnityEngine::Vector2(fraction, 1.0f));
    } catch (...) {
        tickFailed = true;  // 失敗したら二度と触らない (クラッシュ回避)
        dgLogLine("graph: カーソル移動で例外が出たので止めたよ: " + describeException());
    }
}

// ---------------------------------------------------------------------------
// scotland2 の入口 (LiveBoard と同じ形)
// ---------------------------------------------------------------------------
extern "C" void setup(CModInfo* info) {
    info->id = DG_ID;
    info->version = DG_VERSION;
    info->version_long = 0;
    dgLogLine("setup: ローダーが mod を認識したよ");
}

extern "C" void load() {
    dgLog("DensityGraph v%s を読み込んだよ", DG_VERSION);
    dgLogLine("load: mod が読み込まれたよ");
}

extern "C" void late_load() {
    il2cpp_functions::Init();
    // 自作の型 (DensityProbe) をゲームに登録してから、Zenject に渡す。
    custom_types::Register::AutoRegister();
    dgLogLine("late_load: 型の登録まで進んだよ");

    loadConfig();

    // BSML の準備と設定画面の登録。失敗してもグラフ本体は続ける。
    try {
        BSML::Init();
        bool registered = BSML::Register::RegisterSettingsMenu(
            "DensityGraph", onSettingsActivate, false);
        dgLogLine(registered ? "late_load: BSML設定画面を登録したよ"
                                : "late_load: BSML設定画面の登録が false だった");
    } catch (...) {
        dgLogLine("late_load: BSML 初期化で例外が出た: " + describeException());
    }

    // ソロとマルチの両方の曲シーンに、受け取り役を登録する。
    // どちらか片方で失敗しても、もう片方は試す。
    auto installProbe = [](Zenject::DiContainer* container) {
        container->BindInterfacesAndSelfTo<DensityGraph::DensityProbe*>()
            ->AsSingle()
            ->NonLazy();
    };
    try {
        auto zenjector = Lapiz::Zenject::Zenjector::Get();
        zenjector->Install(Lapiz::Zenject::Location::StandardPlayer, installProbe);
        dgLogLine("late_load: StandardPlayer に登録したよ");
        zenjector->Install(Lapiz::Zenject::Location::Multi, installProbe);
        dgLogLine("late_load: Multiplayer にも登録したよ");
    } catch (...) {
        dgLogLine("late_load: Zenjector 登録で例外が出た: " + describeException());
    }
}
