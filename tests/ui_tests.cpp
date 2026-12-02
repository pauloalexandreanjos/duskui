#include "../src/demo/views.hpp"
#include <duskui/ui.hpp>
#include <duskui/ui_json.hpp>
#include "json_value.hpp"
#undef NDEBUG
#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
using namespace dusk;
using namespace dusk::ui;
static bool near(float a, float b) { return std::abs(a - b) < .001f; }
static void rendererIntegrationTest() {
  GraphicsContext gpu;
  const auto root = std::filesystem::path(DUSKUI_TEST_ASSET_ROOT);
  if (!gpu.init(64, 64, root / "external/duskgpu/shaders")) {
    std::cout << "Skipping renderer pixel checks: SDL GPU unavailable\n";
    return;
  }
  const auto format = gpu.getDevice().getSwapchainTextureFormat();
  if (format != SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM &&
      format != SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM) {
    std::cout << "Skipping renderer pixel checks: RGBA8/BGRA8 required\n";
    return;
  }
  const bool bgra = format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
  auto &renderer = gpu.renderer();
  auto &textures = renderer.textures();
  const auto fontPath = (root / "external/duskgpu/assets/AvQest.ttf").string();
  const auto defaultFont = renderer.texts().loadFont("ui-default", fontPath, 16);
  const auto chatFont = renderer.texts().loadFont("ui-chat", fontPath, 14);
  assert(defaultFont != INVALID_FONT && chatFont != INVALID_FONT);
  assert(renderer.texts().createAtlas(defaultFont));
  const auto defaultMetrics = renderer.measureTextGlyphs("MM");
  const auto chatAtlas = renderer.texts().createAtlas("ui-chat", chatFont);
  assert(chatAtlas != INVALID_FONT_ATLAS);
  assert(renderer.measureTextGlyphsFromAtlas(chatAtlas, "MM").w < defaultMetrics.w);
  assert(near(renderer.measureTextGlyphs("MM").w, defaultMetrics.w));
  const auto base = std::filesystem::temp_directory_path() /
      ("duskui-renderer-" + std::to_string(SDL_GetTicksNS()));
  const auto bitmapPath = base.string() + ".bmp";
  const auto spritePath = base.string() + ".json";
  auto *surface = SDL_CreateSurface(2, 1, SDL_PIXELFORMAT_RGBA32);
  assert(surface);
  assert(SDL_WriteSurfacePixel(surface, 0, 0, 255, 0, 0, 255));
  assert(SDL_WriteSurfacePixel(surface, 1, 0, 0, 0, 255, 255));
  assert(SDL_SaveBMP(surface, bitmapPath.c_str()));
  SDL_DestroySurface(surface);
  {
    std::ofstream definition(spritePath);
    definition << R"({"texture":{"name":"integration","file":")"
        << bitmapPath
        << R"("},"frames":{"red":{"x":0,"y":0,"width":1,"height":1},"blue":{"x":1,"y":0,"width":1,"height":1}},"states":{"idle":{"frames":["red","blue"],"frame_duration_ms":100,"loop":true}}})";
  }
  const auto sprite = renderer.sprites().load("integration", spritePath, textures);
  assert(sprite != INVALID_SPRITE_ID);
  assert(textures.execute());
  std::filesystem::remove(bitmapPath);
  std::filesystem::remove(spritePath);
  const auto textureId = textures.getId("integration");
  assert(textureId != INVALID_TEXTURE_ID);

  UIContext ui;
  ui.setViewport(64, 64);
  const auto parent = ui.rootContainer(ui.createView("renderer integration"));
  const auto nativeLabel = ui.createLabel("M");
  assert(ui.setLabelFontAtlas(nativeLabel, chatAtlas));
  assert(ui.addLabel(parent, nativeLabel, Layer::Inner, {32, 8, 32, 16}));
  ui.prepareStaticText(renderer, gpu.getDevice().getWindow(gpu.windowId()), defaultFont);
  assert(ui.label(nativeLabel)->rasterizedText == INVALID_TEXT);
  const auto animated = ui.createSpriteResource(renderer.sprites().access(sprite), "idle");
  const auto plain = ui.createResource(textureId, {0, 0, 2, 1});
  assert(ui.addImage(parent, ui.createImage(animated), Layer::Inner, {0, 0, 8, 8}));
  assert(ui.addImage(parent, ui.createImage(plain), Layer::Inner, {8, 0, 8, 8}));
  const auto smooth = ui.createImage(plain);
  assert(ui.image(smooth)->sampler == SamplerMode::Linear);
  assert(!ui.setImageSampler({}, SamplerMode::Linear));
  assert(!ui.setImageSampler(smooth, static_cast<SamplerMode>(999)));
  assert(ui.addImage(parent, smooth, Layer::Inner, {16, 0, 8, 8}));
  ui.update();
  ui.buildRenderCommands();
  const auto layoutPasses = ui.layoutPasses();
  assert(ui.setImageSampler(smooth, SamplerMode::Nearest));
  ui.buildRenderCommands();
  assert(ui.layoutPasses() == layoutPasses);
  bool nearestCommand = false;
  for (const auto &command : ui.commands())
    if (command.type == CommandType::DrawSprite && command.rect.x == 16 &&
        command.rect.y == 0)
      nearestCommand = command.sampler == SamplerMode::Nearest;
  assert(nearestCommand);
  for (const auto &[resource, x] :
       {std::pair{plain, 0.f}, std::pair{animated, 16.f}}) {
    const auto button = ui.createButton("");
    assert(ui.setButtonIcon(button, resource));
    assert(ui.setButtonEnabled(button, false));
    assert(ui.addButton(parent, button, Layer::Inner, {x, 8, 16, 16}));
  }
  Style nine;
  nine.backgroundType = BackgroundType::NineSlice;
  nine.nineSlice = {plain, 1, 1, 0, 0, 4, 4, 0, 0};
  const auto image = ui.createImage(plain);
  assert(ui.setImageStyle(image, ui.createStyle(nine)));
  assert(ui.setImageSampler(image, SamplerMode::Nearest));
  assert(ui.addImage(parent, image, Layer::Inner, {32, 0, 8, 8}));
  // Filtered artwork must preserve alpha, nine-slice patches, and linear
  // sampling, then restore the host application's sampler selection.
  const auto filterPath = base.string() + "-filter.bmp";
  surface = SDL_CreateSurface(3, 3, SDL_PIXELFORMAT_RGBA32);
  assert(surface);
  for (int y = 0; y < 3; ++y)
    for (int x = 0; x < 3; ++x)
      assert(SDL_WriteSurfacePixel(surface, x, y, 128, 64, 32, 128));
  assert(SDL_SaveBMP(surface, filterPath.c_str()));
  SDL_DestroySurface(surface);
  textures.load("hsv-integration", filterPath);
  assert(textures.execute());
  std::filesystem::remove(filterPath);
  const auto filterResource = ui.createResource(textures.getId("hsv-integration"),
                                                {0, 0, 3, 3});
  const std::array filters{HSVFilter{120, 1, 1}, HSVFilter{0, 1, 1.2f},
                           HSVFilter{0, 0, 1}, HSVFilter{}};
  for (const auto type : {BackgroundType::Texture, BackgroundType::NineSlice}) {
    for (size_t i = 0; i < filters.size(); ++i) {
      Style filtered;
      filtered.backgroundType = type;
      filtered.resource = filterResource;
      filtered.nineSlice = {filterResource, 1, 1, 1, 1, 4, 4, 2, 2};
      filtered.disabledHSV = filters[i];
      const auto button = ui.createButton("");
      assert(ui.setButtonStyle(button, ui.createStyle(filtered)));
      assert(ui.setButtonEnabled(button, false));
      assert(ui.addButton(parent, button, Layer::Inner,
          {float(i * 16), type == BackgroundType::Texture ? 40.f : 48.f, 16, 8}));
    }
  }
  Style animatedFilter;
  animatedFilter.backgroundType = BackgroundType::Texture;
  animatedFilter.resource = animated;
  animatedFilter.disabledHSV = HSVFilter{120, 1, 1};
  const auto animatedButton = ui.createButton("");
  assert(ui.setButtonStyle(animatedButton, ui.createStyle(animatedFilter)));
  assert(ui.setButtonEnabled(animatedButton, false));
  assert(ui.addButton(parent, animatedButton, Layer::Inner, {48, 0, 8, 8}));
  ui.update(.1f); // Both sprite draws must use the second animation frame.
  ui.buildRenderCommands();

  auto *device = gpu.getDevice().pointer();
  SDL_GPUTextureCreateInfo info{};
  info.type = SDL_GPU_TEXTURETYPE_2D;
  info.format = format;
  info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
  info.width = info.height = 64;
  info.layer_count_or_depth = info.num_levels = 1;
  auto *output = SDL_CreateGPUTexture(device, &info);
  assert(output);
  SDL_GPUTransferBufferCreateInfo transferInfo{};
  transferInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
  transferInfo.size = 64 * 64 * 4;
  auto *download = SDL_CreateGPUTransferBuffer(device, &transferInfo);
  assert(download);

  // Exercise both caller sampler settings; UI draws must restore either one.
  for (auto mode : {SamplerMode::Linear, SamplerMode::Nearest}) {
    assert(renderer.changeSamplerMode(mode));
    auto *commands = SDL_AcquireGPUCommandBuffer(device);
    assert(commands);
    Frame frame(commands, nullptr, 64, 64);
    Target target(commands, output, 64, 64);
    target.clear().color(Color(0, 0, 0, 0)).beginPass();
    ui.submitRenderCommands(renderer, frame, target, textures);
    assert(renderer.getSamplerMode() == mode);
    auto &texture = textures.access(textureId);
    renderer.drawText(target, texture, {0, 0, 2, 1}, {0, 32, 8, 8},
                      Color(.5f, .25f, 1, .5f));
    renderer.drawText(target, texture, {0, 0, 2, 1}, {8, 32, 8, 8});
    renderer.drawText(target, texture, {0, 0, 2, 1}, {16, 32, 8, 8},
                      Color(1, 1, 1, 0));
    // The UI must match a direct, unscaled draw from the selected atlas exactly.
    renderer.drawTextGlyphsFromAtlas(frame, target, chatAtlas, "M", 32, 24,
                                     Rect{32, 24, 32, 16});
    target.endPass();
    auto *copy = SDL_BeginGPUCopyPass(commands);
    assert(copy);
    SDL_GPUTextureRegion region{};
    region.texture = output;
    region.w = region.h = 64;
    region.d = 1;
    SDL_GPUTextureTransferInfo transfer{};
    transfer.transfer_buffer = download;
    SDL_DownloadFromGPUTexture(copy, &region, &transfer);
    SDL_EndGPUCopyPass(copy);
    assert(frame.submit());
    assert(SDL_WaitForGPUIdle(device));
    const auto *pixels = static_cast<const Uint8 *>(
        SDL_MapGPUTransferBuffer(device, download, false));
    assert(pixels);
    bool visibleGlyph = false;
    for (int y = 0; y < 16; ++y)
      for (int x = 32; x < 64; ++x) {
        visibleGlyph |= pixels[((8 + y) * 64 + x) * 4 + 3] != 0;
        for (int c = 0; c < 4; ++c)
          assert(std::abs(int(pixels[((8 + y) * 64 + x) * 4 + c]) -
                          int(pixels[((24 + y) * 64 + x) * 4 + c])) <= 1);
      }
    assert(visibleGlyph);
    auto expect = [&](int x, int y, Color color) {
      const float rgba[] = {color.red(), color.green(), color.blue(), color.alpha()};
      for (int channel = 0; channel < 4; ++channel) {
        const int stored = bgra && channel != 3 ? 2 - channel : channel;
        if (std::abs(pixels[(y * 64 + x) * 4 + stored] -
                     std::round(rgba[channel] * 255)) > 2)
          std::cerr << "Pixel (" << x << ", " << y << ") channel " << channel
                    << ": got " << int(pixels[(y * 64 + x) * 4 + stored])
                    << ", expected " << std::round(rgba[channel] * 255) << '\n';
        assert(std::abs(pixels[(y * 64 + x) * 4 + stored] -
                        std::round(rgba[channel] * 255)) <= 2);
      }
    };
    expect(5, 3, Color(0, 0, 1)); // Animated sprite source rectangle.
    expect(11, 3, Color(.625f, 0, .375f)); // Linear interpolation by default.
    expect(12, 3, Color(.375f, 0, .625f));
    expect(19, 3, Color(1, 0, 0)); // Explicit per-image nearest override.
    expect(20, 3, Color(0, 0, 1));
    expect(7, 15, Color(.625f, .625f, .625f)); // Disabled icon blends before grayscale.
    expect(23, 15, Color(.9375f, .9375f, .9375f)); // Disabled animated sprite icon.
    expect(35, 3, Color(1, 0, 0)); // Nine-slice images honor the nearest override.
    expect(36, 3, Color(0, 0, 1));
    // Stay inside the viewport border, which has a debug container outline.
    expect(1, 35, Color(.25f, 0, 0, .5f)); // Tint RGB and alpha blend together.
    expect(7, 35, Color(0, 0, .5f, .5f));
    expect(8, 35, Color(1, 0, 0)); // Untinted drawing remains unaffected.
    expect(15, 35, Color(0, 0, 1));
    expect(16, 35, Color(0, 0, 0, 0));
    expect(53, 3, Color(1, 0, 0)); // Current animated blue frame shifted by 120°.
    const float alpha = 128.f / 255;
    const std::array filteredColors{
        Color(32.f / 255, 128.f / 255, 64.f / 255, alpha),
        Color(128.f / 255 * 1.2f, 64.f / 255 * 1.2f, 32.f / 255 * 1.2f, alpha),
        Color(128.f / 255, 128.f / 255, 128.f / 255, alpha),
        Color(128.f / 255, 64.f / 255, 32.f / 255, alpha)};
    for (int y : {40, 48})
      for (size_t i = 0; i < filteredColors.size(); ++i) {
        const auto c = filteredColors[i];
        const Color blended(c.red() * alpha, c.green() * alpha,
                             c.blue() * alpha, alpha);
        // Include corners, edges, and center so every nine-slice patch is read.
        for (int dy : {0, 4, 7})
          for (int dx : {1, 8, 14})
            expect(int(i * 16) + dx, y + dy, blended);
      }
    SDL_UnmapGPUTransferBuffer(device, download);
  }
  SDL_ReleaseGPUTransferBuffer(device, download);
  SDL_ReleaseGPUTexture(device, output);
}
static void jsonRoundTripTest() {
  std::ifstream source(std::filesystem::path(DUSKUI_TEST_ASSET_ROOT) /
                       "assets/ui/demo.json", std::ios::binary);
  std::string contents((std::istreambuf_iterator<char>(source)), {});
  detail::JsonValue original, restored;
  detail::JsonParser input(contents);
  assert(input.parse(original));
  auto serialized = detail::serializeJson(original);
  detail::JsonParser output(serialized);
  assert(output.parse(restored));
  assert(detail::serializeJson(restored) == serialized);
  assert(original.object()->at("styles").object()->at("button").object()->size() ==
         restored.object()->at("styles").object()->at("button").object()->size());
}
static void jsonLoadingTests() {
  namespace fs = std::filesystem;
  auto path = fs::temp_directory_path() /
              ("duskui-json-" + std::to_string(SDL_GetTicksNS()) + ".json");
  auto load = [&](std::string_view source) {
    std::ofstream out(path, std::ios::binary);
    out << source;
    out.close();
    UIContext ui;
    auto loaded = loadUIJson(ui, path);
    assert(!ui.activeView().valid());
    return loaded;
  };
  auto valid = load(R"({"styles":{
    "container":{"panel":{"type":"solid","color":[0.2,0.3,0.4,1]}},
    "button":{"button":{"type":"solid","color":[0.2,0.3,0.4,1],
      "states":{"hover":[0.3,0.4,0.5,1]}}}}})");
  assert(valid && valid.document.styles.size() == 2);
  assert(valid.document.styles.at("button").contains("button"));
  assert(load(R"({"styles":{"button":{"icon":{"type":"none",
    "iconColors":{"hover":[1,0.78,0.2,1],"pressed":[0.5,0.5,0.5,1]}}}}})"));
  assert(!load(R"({"styles":{"container":{"bad":{"type":"none",
    "iconColors":{"normal":[1,1,1,1]}}}}})"));
  assert(!load(R"({"styles":{"button":{"bad":{"type":"none",
    "iconColors":{"hovre":[1,1,1,1]}}}}})"));
  assert(!load(R"({"styles":{"button":{"bad":{"type":"none",
    "iconColors":{"hover":[2,1,1,1]}}}}})"));
  assert(load("{}"));
  assert(!load("{ invalid"));
  assert(!load(R"({"views":[]})"));
  assert(!load(R"({"initial_view":"menu"})"));
  assert(!load(R"({"styles":{"button":{"bad":{"type":"solid",
    "color":[0,0,0,1],"font":"missing"}}}})"));
  assert(!load(R"({"styles":{"button":{"bad":{"type":"solid",
    "color":[1,2,3,4]}}}})"));
  assert(!load(R"({"styles":{"button":{"bad":{"type":"nine_slice",
    "slice":[1,1,1,1],"dest":[1,1,1,1]}}}})"));
  assert(!load(R"({"styles":{"scrollbar":{"bad":{"type":"sprite",
    "sprite":"missing"}}}})"));
  assert(!load(R"({"fonts":{"f":{"path":"font.ttf","fontsize":0}}})"));
  assert(!load(R"({"sprites":{"image":{"definition":"missing.json",
    "animation":"idle"}}})"));
  assert(load(R"({"styles":{"combo":{"control":{"type":"solid",
    "color":[0.2,0.3,0.4,1],"indicatorColor":[1,0.7,0.2,1]}}}})"));
  assert(!load(R"({"styles":{"button":{"bad":{"type":"solid",
    "color":[0,0,0,1],"indicatorColor":[1,1,1,1]}}}})"));
  assert(!load(R"({"styles":{"combo":{"bad":{"type":"solid",
    "color":[0,0,0,1],"indicatorSprite":"icon"}}}})"));
  assert(!load(R"({"styles":{"combo":{"bad":{"type":"solid",
    "color":[0,0,0,1],"indicatorColor":[2,1,1,1]}}}})"));
  assert(load(R"({"styles":{"checkbox":{"basic":{"type":"solid",
    "color":[0,0,0,1],"markColor":[1,0,0,1],"states":{"hover":[1,1,1,1]}}}}})"));
  assert(!load(R"({"styles":{"button":{"bad":{"type":"solid",
    "color":[0,0,0,1],"markColor":[1,1,1,1]}}}})"));
  assert(!load(R"({"styles":{"checkbox":{"bad":{"type":"solid",
    "color":[0,0,0,1],"markSprite":"missing"}}}})"));
  fs::remove(path);
  UIContext missing;
  assert(!loadUIJson(missing, path));
}
static void hsvJsonLoadingTests() {
  GraphicsContext gpu;
  const auto root = std::filesystem::path(DUSKUI_TEST_ASSET_ROOT);
  if (!gpu.init(64, 64, root / "external/duskgpu/shaders")) return;
  const auto path = std::filesystem::temp_directory_path() /
      ("duskui-hsv-" + std::to_string(SDL_GetTicksNS()) + ".json");
  size_t serial = 0;
  auto load = [&](UIContext &ui, const std::string &style,
                  std::string_view category = "button") {
    {
      std::ofstream file(path);
      file << R"({"sprites":{"skin":{"definition":"window_skin.json","animation":"idle"},
          "gameplay":{"definition":"gameplay_image.json","animation":"idle"}},"styles":{")"
           << category << R"(":{"filtered":)" << style << "}}}";
    }
    return loadUIJson(ui, path, {.renderer = &gpu.renderer(),
        .spriteDirectory = DUSKUI_TEST_SPRITE_ROOT,
        .resourcePrefix = "hsv-test-" + std::to_string(++serial) + "-"});
  };
  for (const auto *type : {"sprite", "nine_slice"}) {
    std::string source = std::string(R"({"type":")") + type + R"(","sprite":"skin",
      "states":{"hover":{"type":"hsv","hueShift":-480,"saturation":0.4,"brightness":1.2},
      "pressed":"gameplay","focused":{"type":"hsv"},"disabled":{"type":"hsv","saturation":0}})";
    if (std::string_view(type) == "nine_slice")
      source += R"(,"slice":[8,8,8,8],"dest":[4,4,4,4])";
    source += "}";
    detail::JsonValue parsed;
    detail::JsonParser parser(source);
    assert(parser.parse(parsed));
    UIContext ui;
    auto loaded = load(ui, detail::serializeJson(parsed));
    assert(loaded);
    const auto *style = ui.style(loaded.document.styles.at("button").at("filtered"));
    assert(style && style->hoverHSV && style->focusedHSV && style->disabledHSV);
    assert(near(style->hoverHSV->hueShift, -480) &&
           near(style->hoverHSV->saturation, .4f) &&
           near(style->hoverHSV->brightness, 1.2f));
    assert(near(style->focusedHSV->hueShift, 0) &&
           near(style->focusedHSV->saturation, 1) &&
           near(style->focusedHSV->brightness, 1));
    assert(near(style->disabledHSV->saturation, 0));
    assert(!style->hoverResource.valid() && !style->pressedHSV);
    assert(style->pressedResource == loaded.document.resources.at("gameplay"));
  }
  for (const auto *invalid : {
       R"({"type":"rgb"})", R"({"hueShift":120})",
       R"({"type":"hsv","hueShift":"120"})", R"({"type":"hsv","hueShift":true})",
       R"({"type":"hsv","hueShift":1e40})", R"({"type":"hsv","saturation":-1})",
       R"({"type":"hsv","brightness":-1})", R"({"type":"hsv","brightness":null})",
       R"({"type":"hsv","value":1.2})", R"({"type":"hsv","sprite":"skin"})",
       "[]", "12", "null"}) {
    UIContext ui;
    const auto loaded = load(ui, std::string(
        R"({"type":"sprite","sprite":"skin","states":{"hover":)") + invalid + "}}");
    // The error must come from state validation, not malformed fixture JSON.
    assert(!loaded && loaded.error.find(".states.hover") != std::string::npos);
  }
  for (const auto *category : {"button", "combo"}) {
    UIContext ui;
    assert(!load(ui, R"({"type":"solid","color":[0,0,0,1],
      "states":{"hover":{"type":"hsv"}}})", category));
  }
  UIContext ui;
  assert(!load(ui, R"({"type":"sprite","sprite":"skin",
    "states":{"hover":{"type":"hsv"}}})", "combo"));
  std::filesystem::remove(path);
}
static void demoJsonLoadingTest() {
  GraphicsContext gpu;
  const auto root = std::filesystem::path(DUSKUI_TEST_ASSET_ROOT);
  if (!gpu.init(128, 128, root / "external/duskgpu/shaders"))
    return; // An SDL GPU backend is not available on every test host.
  {
    UIContext themeUi;
    auto theme = loadUIJson(themeUi, root / "assets/ui/style_creator_theme.json",
                            {.renderer = &gpu.renderer(),
                             .resourcePrefix = "test-style-creator-theme-"});
    assert(theme);
    assert(theme.document.glyphFont == theme.document.fonts.at("chrome"));
    for (const auto &name : {"standard", "accent", "selected", "danger"}) {
      const auto *style = themeUi.style(theme.document.styles.at("button").at(name));
      assert(style && !near(style->normal.red(), style->hover.red()) &&
             !near(style->normal.red(), style->focused.red()) &&
             !near(style->hover.red(), style->focused.red()));
    }
    assert(theme.document.styles.at("input").contains("field"));
    assert(theme.document.styles.at("combo").contains("field"));

    UIContext ui;
    auto loaded = loadUIJson(ui, root / "assets/ui/demo.json",
                             {.renderer = &gpu.renderer(),
                              .spriteDirectory = DUSKUI_TEST_SPRITE_ROOT});
    assert(loaded && loaded.document.resources.size() == 2);
    const auto *checkboxStyle = ui.style(loaded.document.styles.at("checkbox").at("sprite"));
    assert(checkboxStyle && checkboxStyle->checkboxMarkResource ==
                                loaded.document.resources.at("gameplay"));
    UIContext secondContext;
    auto second = loadUIJson(secondContext, root / "assets/ui/demo.json",
                             {.renderer = &gpu.renderer(),
                              .spriteDirectory = DUSKUI_TEST_SPRITE_ROOT,
                              .resourcePrefix = "second-document-"});
    assert(second && second.document.fonts.size() == 2 &&
           second.document.resources.size() == 2);
    const auto statePath = std::filesystem::temp_directory_path() /
        ("duskui-button-states-" + std::to_string(SDL_GetTicksNS()) + ".json");
    {
      std::ofstream stateFile(statePath);
      stateFile << R"({"sprites":{"skin":{"definition":"window_skin.json","animation":"idle"},"gameplay":{"definition":"gameplay_image.json","animation":"idle"}},"styles":{"button":{"spriteStates":{"type":"sprite","sprite":"skin","states":{"hover":"gameplay","disabled":"gameplay"}},"nineStates":{"type":"nine_slice","sprite":"skin","slice":[16,16,16,16],"dest":[24,24,24,24],"states":{"pressed":"gameplay"}}},"combo":{"spriteIndicator":{"type":"sprite","sprite":"skin","indicatorSprite":"gameplay"},"nineIndicator":{"type":"nine_slice","sprite":"skin","slice":[16,16,16,16],"dest":[24,24,24,24],"indicatorSprite":"gameplay"}}}})";
    }
    auto stateDocument = loadUIJson(secondContext, statePath,
        {.renderer = &gpu.renderer(), .spriteDirectory = DUSKUI_TEST_SPRITE_ROOT,
         .resourcePrefix = "button-states-"});
    std::filesystem::remove(statePath);
    assert(stateDocument);
    const auto *spriteStates = secondContext.style(
        stateDocument.document.styles.at("button").at("spriteStates"));
    const auto *nineStates = secondContext.style(
        stateDocument.document.styles.at("button").at("nineStates"));
    assert(spriteStates && nineStates);
    assert(spriteStates->resource == stateDocument.document.resources.at("skin"));
    assert(spriteStates->hoverResource == stateDocument.document.resources.at("gameplay"));
    assert(spriteStates->disabledResource == stateDocument.document.resources.at("gameplay"));
    assert(!spriteStates->pressedResource.valid());
    assert(nineStates->nineSlice.resource == stateDocument.document.resources.at("skin"));
    assert(nineStates->pressedResource == stateDocument.document.resources.at("gameplay"));
    assert(!nineStates->hoverResource.valid());
    for (const auto &name : {"spriteIndicator", "nineIndicator"}) {
      const auto *indicatorStyle = secondContext.style(
          stateDocument.document.styles.at("combo").at(name));
      assert(indicatorStyle && indicatorStyle->comboIndicatorResource ==
                                   stateDocument.document.resources.at("gameplay"));
    }
    auto indicatorRoot = secondContext.rootContainer(
        secondContext.createView("loaded sprite indicators"));
    for (const auto &name : {"spriteIndicator", "nineIndicator"}) {
      auto combo = secondContext.createCombo({name});
      assert(secondContext.setComboStyle(combo,
          stateDocument.document.styles.at("combo").at(name)));
      assert(secondContext.addCombo(indicatorRoot, combo, Layer::Inner,
                                    {0, 0, 240, 42}));
    }
    secondContext.buildRenderCommands();
    size_t spriteIndicators = 0;
    for (const auto &command : secondContext.commands()) {
      if (command.type != CommandType::DrawSprite || command.resource !=
          stateDocument.document.resources.at("gameplay")) continue;
      // The loaded indicator uses a 107x204 sprite frame, not Resource::source.
      assert(near(command.rect.h, 34));
      assert(near(command.rect.w, 34.f * 107.f / 204.f));
      ++spriteIndicators;
    }
    assert(spriteIndicators == 2);
    const auto animatedPath = std::filesystem::temp_directory_path() /
        ("duskui-indicator-animation-" + std::to_string(SDL_GetTicksNS()) + ".json");
    {
      std::ofstream definition(animatedPath);
      definition << R"({"texture":{"name":"test-indicator-animation","file":")"
          << (root / "assets/image.png").generic_string()
          << R"("},"frames":{"tall":{"x":0,"y":0,"width":12,"height":24},"wide":{"x":0,"y":0,"width":24,"height":12}},"states":{"idle":{"frames":["tall","wide"],"frame_duration_ms":100,"loop":true}}})";
    }
    const auto animatedSprite = gpu.renderer().sprites().load(
        "test-indicator-animation", animatedPath.string(), gpu.renderer().textures());
    std::filesystem::remove(animatedPath);
    assert(animatedSprite != INVALID_SPRITE_ID);
    assert(gpu.renderer().textures().execute());
    UIContext animatedUi;
    auto animatedRoot = animatedUi.rootContainer(animatedUi.createView("animated indicator"));
    auto animatedIcon = animatedUi.createSpriteResource(
        gpu.renderer().sprites().access(animatedSprite), "idle");
    Style animatedStyle;
    animatedStyle.backgroundType = BackgroundType::Texture;
    animatedStyle.comboIndicatorResource = animatedIcon;
    auto animatedCombo = animatedUi.createCombo({"Animated"});
    assert(animatedUi.setComboStyle(animatedCombo, animatedUi.createStyle(animatedStyle)));
    assert(animatedUi.addCombo(animatedRoot, animatedCombo, Layer::Inner, {0, 0, 240, 42}));
    auto checkAnimatedSize = [&](float width, float height) {
      animatedUi.buildRenderCommands();
      bool found = false;
      for (const auto &command : animatedUi.commands()) {
        if (command.type == CommandType::DrawSprite && command.resource == animatedIcon) {
          assert(near(command.rect.w, width) && near(command.rect.h, height));
          found = true;
        }
      }
      assert(found);
    };
    checkAnimatedSize(17, 34);
    animatedUi.update(.1f);
    checkAnimatedSize(34, 17);
    assert(loaded.document.fonts.size() == 2);
    assert(loaded.document.defaultFont == loaded.document.fonts.at("myfont22"));
    assert(loaded.document.glyphFont == loaded.document.fonts.at("myfont18"));
    assert(ui.style(loaded.document.styles.at("button").at("button"))->font ==
           loaded.document.fonts.at("myfont22"));
    assert(ui.style(loaded.document.styles.at("window").at("window"))
               ->backgroundType == BackgroundType::NineSlice);
    assert(ui.style(loaded.document.styles.at("scrollbar").at("spriteThumb"))
               ->backgroundType == BackgroundType::Texture);
    auto views = demo::buildViews(ui, loaded.document, 0);
    assert(ui.activeView() == views.views.at("menu"));
    assert(ui.label(views.labels.at("button_status"))->font ==
           loaded.document.glyphFont);
    assert(ui.input(views.inputs.at("components_input"))->font ==
           loaded.document.glyphFont);
    auto small = ui.createLabel("Font size check");
    auto large = ui.createLabel("Font size check");
    assert(ui.setLabelFont(small, loaded.document.glyphFont));
    assert(ui.setLabelFont(large, loaded.document.defaultFont));
    auto &window = gpu.getDevice().getWindow(gpu.windowId());
    ui.prepareStaticText(gpu.renderer(), window, loaded.document.defaultFont);
    assert(ui.label(small)->rasterizedText != INVALID_TEXT);
    assert(ui.label(large)->rasterizedText != INVALID_TEXT);
    assert(gpu.renderer()
               .texts()
               .accessText(ui.label(small)->rasterizedText)
               .getHeight() < gpu.renderer()
                                  .texts()
                                  .accessText(ui.label(large)->rasterizedText)
                                  .getHeight());
    assert(views.views.size() == 2);
    assert(views.elements.contains("basic_window"));
    assert(ui.container(views.containers.at("components_nested_panel"))
               ->followParentResize);
    assert(ui.setContainerSize(views.containers.at("components_window"), 750,
                               550));
    assert(ui.changeView(views.views.at("game")));
    ui.update();
    assert(near(
        ui.container(views.containers.at("components_nested_panel"))->outer.w,
        670));
    assert(!views.elements.contains("inventory_window"));
    assert(!ui.element(views.elements.at("basic_window"))->placement.visible);
    assert(ui.button(views.buttons.at("open_example"))->actionId == 11);
    assert(ui.element(views.elements.at("gameplay_image"))->component.type ==
           ComponentType::Image);
    assert(ui.image(views.images.at("gameplay_image")));
    assert(ui.setScrollbarStyles(
        views.containers.at("scroll_window"),
        loaded.document.styles.at("scrollbar").at("track"),
        loaded.document.styles.at("scrollbar").at("spriteThumb")));
    assert(ui.setVisible(views.elements.at("scroll_window"), true));
    ui.buildRenderCommands();
    bool spriteThumb = false;
    for (const auto &command : ui.commands())
      spriteThumb |= command.type == CommandType::DrawSprite &&
                     command.resource == loaded.document.resources.at("skin") &&
                     command.rect.w <= 5;
    assert(spriteThumb);
    for (int scenario = 1; scenario <= 4; ++scenario) {
      auto mounted = demo::buildViews(ui, loaded.document, scenario);
      assert(ui.activeView() == mounted.views.at("menu"));
      assert(mounted.elements.contains(scenario == 1   ? "inventory_window"
                                       : scenario == 2 ? "hud_panel_0"
                                       : scenario == 3 ? "alignment_gallery"
                                                       : "main_input"));
      ui.update();
      if (scenario == 4) {
        SDL_Event hover{};
        hover.type = SDL_EVENT_MOUSE_MOTION;
        hover.motion.x = 100;
        hover.motion.y = 150;
        ui.processEvent(hover);
        ui.update(HintDelaySeconds + HintFadeSeconds / 2);
        ui.prepareStaticText(gpu.renderer(), window, loaded.document.defaultFont);
        ui.buildRenderCommands();
        bool hintReady = false;
        TextId hintTexture = INVALID_TEXT;
        for (const auto &command : ui.commands())
          if (command.type == CommandType::DrawHint) {
            hintReady = command.text == "Type a message here" &&
                        command.textTexture != INVALID_TEXT;
            hintTexture = command.textTexture;
            assert(near(command.color.alpha(), .5f));
          }
        assert(hintReady);
        auto hintFrame = gpu.renderer().begin();
        assert(hintFrame);
        auto &hintTarget = hintFrame->getSwapchainTarget();
        hintTarget.clear().color(Color(0, 0, 0, 1)).beginPass();
        ui.submitRenderCommands(gpu.renderer(), *hintFrame, hintTarget,
                                gpu.renderer().textures());
        hintTarget.endPass();
        assert(gpu.renderer().render(*hintFrame));
        ui.update(HintFadeSeconds);
        ui.prepareStaticText(gpu.renderer(), window, loaded.document.defaultFont);
        ui.buildRenderCommands();
        bool reusedHint = false;
        for (const auto &command : ui.commands())
          if (command.type == CommandType::DrawHint) {
            reusedHint = command.textTexture == hintTexture;
            assert(near(command.color.alpha(), 1));
          }
        assert(reusedHint);
        auto &textures = gpu.renderer().textures();
        textures.load("test-input-demo-icon", (root / "assets/icon.webp").string());
        auto iconTexture = textures.findId("test-input-demo-icon");
        assert(iconTexture && textures.execute());
        const auto &texture = textures.access(*iconTexture);
        auto icon = ui.createResource(*iconTexture,
                                      {0, 0, float(texture.getWidth()),
                                       float(texture.getHeight())});
        auto iconButton = mounted.buttons.at("icon_button");
        assert(ui.setButtonIcon(iconButton, icon));
        auto textbox = mounted.textboxes.at("main_textbox");
        assert(ui.textbox(textbox)->font == loaded.document.glyphFont);
        auto checkbox = mounted.checkboxes.at("main_checkbox");
        assert(ui.checkbox(checkbox) && !ui.checkbox(checkbox)->checked);
        assert(ui.checkbox(checkbox)->style == loaded.document.styles.at("checkbox").at("basic"));
        SDL_Event down{};
        down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        down.button.button = SDL_BUTTON_LEFT;
        down.button.x = 360;
        down.button.y = 230;
        SDL_Event up = down;
        up.type = SDL_EVENT_MOUSE_BUTTON_UP;
        ui.drainEvents();
        ui.processEvent(down);
        ui.processEvent(up);
        assert(ui.checkbox(checkbox)->checked);
        bool checkboxChanged = false;
        for (const auto &event : ui.drainEvents())
          checkboxChanged |= event.type == UIEventType::ValueChanged &&
                             event.actionId == 45 &&
                             event.source == componentRef(ComponentType::Checkbox, checkbox);
        assert(checkboxChanged);
        ui.buildRenderCommands();
        bool iconRendered = false;
        for (const auto &command : ui.commands())
          iconRendered |= command.type == CommandType::DrawSprite &&
                          command.resource == icon && command.rect.w > 0;
        assert(iconRendered);
        bool multiline = false;
        for (const auto &command : ui.commands())
          multiline |= command.type == CommandType::DrawText &&
                       command.multiline &&
                       command.text == "First line\nSecond line";
        assert(multiline);
      }
    }
    auto styleView = ui.createView("Style paints");
    auto styleRoot = ui.rootContainer(styleView);
    auto spriteButton = ui.createButton("Sprite");
    assert(ui.setButtonStyle(
        spriteButton, loaded.document.styles.at("button").at("spriteButton")));
    assert(
        ui.addButton(styleRoot, spriteButton, Layer::Inner, {10, 10, 120, 40}));
    auto badge = ui.createLabel("Badge");
    assert(ui.setLabelStyle(badge,
                            loaded.document.styles.at("label").at("badge")));
    assert(near(ui.label(badge)->color.red(), .9f));
    assert(ui.addLabel(styleRoot, badge, Layer::Inner, {10, 60, 120, 40}));
    auto spriteInput = ui.createInput("Type");
    assert(ui.setInputStyle(
        spriteInput, loaded.document.styles.at("input").at("spriteControl")));
    assert(
        ui.addInput(styleRoot, spriteInput, Layer::Inner, {10, 110, 120, 40}));
    auto nineCombo = ui.createCombo({"One", "Two"});
    assert(ui.setComboStyle(
        nineCombo, loaded.document.styles.at("combo").at("nineControl")));
    assert(ui.addCombo(styleRoot, nineCombo, Layer::Inner, {10, 160, 120, 40}));
    auto framedImage = ui.createImage(loaded.document.resources.at("gameplay"));
    assert(ui.setImageStyle(framedImage,
                            loaded.document.styles.at("image").at("framed")));
    assert(
        ui.addImage(styleRoot, framedImage, Layer::Inner, {10, 210, 120, 40}));
    assert(ui.changeView(styleView));
    ui.buildRenderCommands();
    bool buttonSprite = false, labelSolid = false, inputSprite = false;
    bool comboNine = false, imageNine = false;
    for (const auto &command : ui.commands()) {
      buttonSprite |=
          command.type == CommandType::DrawSprite && near(command.rect.y, 10);
      labelSolid |= command.type == CommandType::DrawRect &&
                    near(command.rect.y, 60) && near(command.color.red(), .1f);
      inputSprite |=
          command.type == CommandType::DrawSprite && near(command.rect.y, 110);
      comboNine |= command.type == CommandType::DrawNineSlice &&
                   near(command.rect.y, 160);
      imageNine |= command.type == CommandType::DrawNineSlice &&
                   near(command.rect.y, 210);
    }
    assert(buttonSprite && labelSolid && inputSprite && comboNine && imageNine);
  }
  {
    auto path =
        std::filesystem::temp_directory_path() /
        ("duskui-font-error-" + std::to_string(SDL_GetTicksNS()) + ".json");
    std::ofstream out(path);
    out << R"({"fonts":{"missing":{"path":"missing-font.ttf","fontsize":18}}})";
    out.close();
    UIContext ui;
    auto result = loadUIJson(ui, path, {.renderer = &gpu.renderer()});
    assert(result.error.find("font file not found") != std::string::npos);
    std::filesystem::remove(path);
  }
  gpu.destroy();
}
static void poolTests() {
  ComponentPool<int, ButtonTag> p;
  auto first = p.create(3);
  assert(p.contains(first) && *p.tryGet(first) == 3);
  auto bad = first;
  bad.generation++;
  assert(!p.contains(bad));
  for (int i = 0; i < 1000; ++i)
    p.create(i);
  assert(*p.tryGet(first) == 3);
  assert(p.destroy(first));
  assert(!p.contains(first));
  auto reused = p.create(7);
  assert(reused.index == first.index && reused.generation != first.generation &&
         !p.destroy(first));
  assert(!p.contains(ButtonId{UINT32_MAX, 1}));
}
static void hierarchyAndLayout() {
  UIContext ui;
  auto v = ui.createView("A");
  auto root = ui.rootContainer(v);
  auto second = ui.createView("B");
  auto parent = ui.createContainer(300, 200);
  auto placed = ui.addInnerContainer(root, parent, {10, 10, 300, 200});
  assert(placed);
  ui.setMargins(parent, {20, 0, 15, 0});
  auto label = ui.createLabel("child");
  auto child = ui.addLabel(parent, label, Layer::Inner, {5, 5, 20, 20});
  assert(child);
  ui.update();
  auto *e = ui.element(child.value);
  assert(near(e->rect.x, 30) && near(e->rect.y, 35));
  Placement center{55, 70, 20, 20, Alignment::Center, Alignment::Center};
  assert(ui.setPlacement(child.value, center));
  ui.update();
  e = ui.element(child.value);
  assert(near(e->rect.x, 10 + 15 + (285 - 20) * .5f) &&
         near(e->rect.y, 10 + 20 + (180 - 20) * .5f));
  Placement end{5, 7, 20, 20, Alignment::End, Alignment::End};
  ui.setPlacement(child.value, end);
  ui.update();
  e = ui.element(child.value);
  assert(near(e->rect.x, 10 + 15 + 285 - 20 - 5) &&
         near(e->rect.y, 10 + 20 + 180 - 20 - 7));
  auto nested = ui.createContainer(30, 30);
  auto nest = ui.addInnerContainer(parent, nested, {0, 0, 30, 30});
  assert(nest);
  auto cycle = ui.addInnerContainer(nested, parent, {0, 0, 20, 20});
  assert(!cycle);
  for (size_t i = 0; i < INNER_BUFFER_SIZE - 2; ++i)
    assert(ui.addLabel(parent, ui.createLabel("x"), Layer::Inner,
                       {float(i), 0, 5, 5}));
  assert(!ui.addLabel(parent, ui.createLabel("overflow"), Layer::Inner,
                      {0, 0, 5, 5}));
  assert(ui.remove(child.value));
  assert(!ui.element(child.value));
  assert(ui.changeView(second));
  assert(ui.changeView(v));
  assert(ui.container(parent));
  assert(ui.destroyView(second));
  assert(!ui.rootContainer(second).valid());
  assert(ui.destroyContainer(parent));
  assert(!ui.container(parent));
  assert(!ui.element(nest.value));
}
static void scrollAndCommands() {
  UIContext ui;
  auto v = ui.createView("scroll");
  auto root = ui.rootContainer(v);
  auto c = ui.createContainer(100, 100);
  ui.addInnerContainer(root, c, {10, 10, 100, 100});
  ui.setMargins(c, {10, 10, 10, 10});
  ui.setScrollable(c, true);
  Style s;
  s.backgroundType = BackgroundType::SolidColor;
  s.backgroundColor = Color(.2f, .3f, .4f, .5f);
  ui.setContainerStyle(c, ui.createStyle(s));
  auto a = ui.addButton(c, ui.createButton("inner", 1), Layer::Inner,
                        {-20, 120, 40, 20});
  auto b = ui.addButton(c, ui.createButton("fixed", 2), Layer::Outer,
                        {0, 0, 40, 20});
  assert(a && b);
  ui.update();
  auto *cp = ui.container(c);
  assert(near(cp->scrollMinX, -20) && near(cp->scrollMaxY, 60));
  float fixedY = ui.element(b.value)->rect.y;
  assert(ui.setScroll(c, -20, 60));
  ui.update();
  assert(near(ui.element(b.value)->rect.y, fixedY));
  assert(near(ui.element(a.value)->rect.y, 10 + 10 + 120 - 60));
  auto *inner = ui.element(a.value);
  assert(inner->clip.h > 0);
  assert(ui.hitTest(inner->rect.x + 5, inner->rect.y + 5) == a.value);
  ui.buildRenderCommands();
  const auto &cmds = ui.commands();
  int bg = -1, innerText = -1, outerText = -1;
  int depth = 0;
  for (size_t i = 0; i < cmds.size(); ++i) {
    if (cmds[i].type == CommandType::PushClip)
      ++depth;
    else if (cmds[i].type == CommandType::PopClip)
      --depth;
    else if (cmds[i].type == CommandType::DrawRect && bg < 0)
      bg = int(i);
    else if (cmds[i].type == CommandType::DrawText && cmds[i].text == "inner")
      innerText = int(i);
    else if (cmds[i].type == CommandType::DrawText && cmds[i].text == "fixed")
      outerText = int(i);
    assert(depth >= 0);
  }
  assert(depth == 0 && bg >= 0 && innerText > bg && outerText > innerText);
  auto passes = ui.layoutPasses();
  ui.buildRenderCommands();
  assert(ui.layoutPasses() == passes);
  const auto cachedRect = ui.element(a.value)->rect;
  ui.forceLayout();
  ui.buildRenderCommands();
  assert(ui.layoutPasses() == passes + 1);
  assert(near(ui.element(a.value)->rect.x, cachedRect.x));
  assert(near(ui.element(a.value)->rect.y, cachedRect.y));
}
static void scrollbarCommands() {
  UIContext ui;
  auto root = ui.rootContainer(ui.createView("scrollbar"));
  auto panel = ui.createContainer(100, 100);
  assert(ui.addInnerContainer(root, panel, {10, 10, 100, 100}));
  assert(ui.setScrollable(panel, true));
  auto farLabel =
      ui.addLabel(panel, ui.createLabel("far"), Layer::Inner, {0, 180, 40, 20});
  assert(farLabel);

  auto scrollbar = [&]() {
    ui.buildRenderCommands();
    Rect track{}, thumb{};
    int tracks = 0, thumbs = 0;
    for (const auto &command : ui.commands()) {
      if (command.type != CommandType::DrawRect)
        continue;
      if (near(command.color.red(), .08f) &&
          near(command.color.green(), .09f) &&
          near(command.color.blue(), .12f)) {
        track = command.rect;
        ++tracks;
      } else if (near(command.color.red(), .55f) &&
                 near(command.color.green(), .60f) &&
                 near(command.color.blue(), .68f)) {
        thumb = command.rect;
        ++thumbs;
      }
    }
    assert(tracks == 1 && thumbs == 1);
    return std::pair{track, thumb};
  };

  auto [track, topThumb] = scrollbar();
  assert(track.x > ui.container(panel)->content.x + 80);
  assert(near(topThumb.y, track.y) && topThumb.h < track.h);
  assert(ui.setScroll(panel, 0, ui.container(panel)->scrollMaxY));
  auto [bottomTrack, bottomThumb] = scrollbar();
  assert(near(bottomTrack.y, track.y));
  assert(near(bottomThumb.y + bottomThumb.h, track.y + track.h));
  assert(ui.remove(farLabel.value));
  ui.buildRenderCommands();
  for (const auto &command : ui.commands())
    assert(command.type != CommandType::DrawRect ||
           !near(command.color.red(), .55f));
}
static void alignmentAndResizeTests() {
  UIContext ui;
  auto v = ui.createView("gallery");
  auto root = ui.rootContainer(v);
  auto c = ui.createContainer(100, 100);
  ui.addInnerContainer(root, c, {20, 30, 100, 100});
  ui.setMargins(c, {10, 10, 10, 10});
  for (int y = 0; y < 3; ++y)
    for (int x = 0; x < 3; ++x) {
      Placement p{
          5, 7, 10, 10, static_cast<Alignment>(x), static_cast<Alignment>(y)};
      auto e = ui.addLabel(c, ui.createLabel("x"), Layer::Inner, p);
      assert(e);
      ui.update();
      float expectedX = x == 0 ? 35 : x == 1 ? 65 : 95;
      float expectedY = y == 0 ? 47 : y == 1 ? 75 : 103;
      assert(near(ui.element(e.value)->rect.x, expectedX));
      assert(near(ui.element(e.value)->rect.y, expectedY));
    }
  assert(ui.setSizeLimits(c, 80, 70, 150, 130));
  assert(ui.setContainerSize(c, 200, 200));
  ui.update();
  assert(near(ui.container(c)->outer.w, 150) &&
         near(ui.container(c)->outer.h, 130));
  assert(ui.setContainerSize(c, 0, 0));
  ui.update();
  assert(near(ui.container(c)->outer.w, 80) &&
         near(ui.container(c)->outer.h, 70));
}
static void followParentResizeTests() {
  UIContext ui;
  ui.setViewport(600, 400);
  auto root = ui.rootContainer(ui.createView("follow"));
  auto parent = ui.createContainer(300, 200);
  auto parentElement = ui.addInnerContainer(root, parent, {50, 40, 300, 200});
  assert(parentElement);
  assert(ui.setMargins(parent, {10, 20, 15, 25}));
  auto inner = ui.createContainer(200, 100);
  auto innerElement = ui.addInnerContainer(parent, inner, {12, 8, 200, 100});
  assert(innerElement);
  assert(ui.setSizeLimits(inner, 170, 70, 250, 120));
  assert(ui.setFollowParentResize(inner, true));
  auto outer = ui.createContainer(100, 80);
  auto outerElement = ui.addOuterContainer(parent, outer, {10, 6, 100, 80});
  assert(outerElement);
  assert(ui.setFollowParentResize(outer, true));
  auto fixed = ui.createContainer(40, 30);
  assert(ui.addInnerContainer(parent, fixed, {0, 0, 40, 30}));
  auto grandchild = ui.createContainer(50, 30);
  assert(ui.addInnerContainer(inner, grandchild, {0, 0, 50, 30}));
  assert(ui.setFollowParentResize(grandchild, true));
  ui.update();
  assert(near(ui.container(inner)->outer.w, 200));
  assert(near(ui.container(grandchild)->outer.w, 50));
  assert(ui.setContainerSize(parent, 360, 230));
  ui.update();
  assert(near(ui.container(inner)->outer.w, 250));
  assert(near(ui.container(inner)->outer.h, 120));
  assert(near(ui.container(outer)->outer.w, 160));
  assert(near(ui.container(outer)->outer.h, 110));
  assert(near(ui.container(grandchild)->outer.w, 100));
  assert(near(ui.container(grandchild)->outer.h, 50));
  assert(near(ui.container(fixed)->outer.w, 40));
  assert(near(ui.container(inner)->outer.x, 77));
  assert(near(ui.element(innerElement.value)->placement.width, 250));
  assert(ui.setContainerSize(parent, 280, 180));
  ui.update();
  assert(near(ui.container(inner)->outer.w, 180));
  assert(near(ui.container(inner)->outer.h, 80));
  assert(near(ui.container(outer)->outer.w, 80));
  assert(near(ui.container(outer)->outer.h, 60));
  assert(near(ui.container(grandchild)->outer.w, 30));
  assert(ui.setFollowParentResize(inner, false));
  assert(ui.setContainerSize(parent, 300, 200));
  ui.update();
  assert(near(ui.container(inner)->outer.w, 180));
  assert(near(ui.container(outer)->outer.w, 100));
  assert(ui.setFollowParentResize(inner, true));
  assert(ui.setContainerSize(parent, 330, 210));
  ui.update();
  assert(near(ui.container(inner)->outer.w, 210));
  assert(ui.setContainerSize(parent, 350, 230));
  ui.update();
  assert(near(ui.container(inner)->outer.w, 230));
  assert(near(ui.container(inner)->outer.h, 110));
  auto viewportChild = ui.createContainer(100, 80);
  assert(ui.addInnerContainer(root, viewportChild, {0, 0, 100, 80}));
  assert(ui.setFollowParentResize(viewportChild, true));
  ui.setViewport(620, 430);
  ui.update();
  assert(near(ui.container(viewportChild)->outer.w, 120));
  assert(near(ui.container(viewportChild)->outer.h, 110));
  assert(!ui.setFollowParentResize({}, true));
}
static void wheelAndClipTests() {
  UIContext ui;
  auto view = ui.createView("wheel");
  auto root = ui.rootContainer(view);
  auto outer = ui.createContainer(100, 100);
  ui.addInnerContainer(root, outer, {0, 0, 100, 100});
  ui.setScrollable(outer, true);
  auto inner = ui.createContainer(60, 60);
  ui.addInnerContainer(outer, inner, {10, 10, 60, 60});
  ui.setScrollable(inner, true);
  ui.addLabel(inner, ui.createLabel("far"), Layer::Inner, {0, 140, 30, 20});
  ui.addLabel(outer, ui.createLabel("far"), Layer::Inner, {0, 200, 30, 20});
  SDL_Event move{};
  move.type = SDL_EVENT_MOUSE_MOTION;
  move.motion.x = 20;
  move.motion.y = 20;
  ui.processEvent(move);
  SDL_Event wheel{};
  wheel.type = SDL_EVENT_MOUSE_WHEEL;
  wheel.wheel.y = -1;
  assert(ui.processEvent(wheel));
  assert(ui.container(inner)->scrollY > 0);
  ui.setScroll(inner, 0, 1000);
  float atEnd = ui.container(inner)->scrollY;
  assert(ui.processEvent(wheel));
  assert(near(ui.container(inner)->scrollY, atEnd) &&
         ui.container(outer)->scrollY > 0);
  auto clipped = ui.addButton(inner, ui.createButton("hidden"), Layer::Inner,
                              {0, 300, 30, 20});
  assert(clipped);
  ui.update();
  assert(!ui.hitTest(15, 315).valid());
}
static void interactionResizeTests() {
  UIContext ui;
  auto view = ui.createView("resize");
  auto root = ui.rootContainer(view);
  auto c = ui.createContainer(100, 100);
  auto placed = ui.addInnerContainer(root, c, {50, 50, 100, 100});
  assert(placed);
  ui.setResizable(c, true);
  ui.setSizeLimits(c, 80, 80, 120, 120);
  ui.update();
  SDL_Event down{};
  down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  down.button.button = SDL_BUTTON_LEFT;
  down.button.x = 150;
  down.button.y = 150;
  assert(ui.processEvent(down));
  SDL_Event motion{};
  motion.type = SDL_EVENT_MOUSE_MOTION;
  motion.motion.x = 220;
  motion.motion.y = 220;
  assert(ui.processEvent(motion));
  ui.update();
  assert(near(ui.container(c)->outer.w, 120) &&
         near(ui.container(c)->outer.h, 120));
  SDL_Event up{};
  up.type = SDL_EVENT_MOUSE_BUTTON_UP;
  up.button.button = SDL_BUTTON_LEFT;
  up.button.x = 220;
  up.button.y = 220;
  assert(ui.processEvent(up));
  assert(!ui.destroyContainer(root));
  assert(ui.setViewEnabled(view, false));
  assert(!ui.hitTest(60, 60).valid());
  assert(ui.setViewEnabled(view, true));
  assert(ui.container(c));
}
static void centeredWindowResizeTests() {
  struct ResizeCase {
    float gripX, gripY, moveX, moveY;
    Rect expected;
    Alignment alignX, alignY;
  };
  const ResizeCase cases[] = {
      {300, 200, 320, 200, {200, 160, 120, 80}, Alignment::Start,
       Alignment::Center},
      {250, 240, 250, 255, {200, 160, 100, 95}, Alignment::Center,
       Alignment::Start},
      {200, 200, 180, 200, {180, 160, 120, 80}, Alignment::Start,
       Alignment::Center},
      {250, 160, 250, 145, {200, 145, 100, 95}, Alignment::Center,
       Alignment::Start},
      {300, 240, 320, 255, {200, 160, 120, 95}, Alignment::Start,
       Alignment::Start},
  };
  for (const auto &sample : cases) {
    UIContext ui;
    ui.setViewport(500, 400);
    auto root = ui.rootContainer(ui.createView("centered resize"));
    auto window = ui.createContainer(100, 80);
    auto placed = ui.addInnerContainer(
        root, window,
        {0, 0, 100, 80, Alignment::Center, Alignment::Center});
    assert(placed);
    assert(ui.setResizable(window, true));
    ui.update();
    assert(near(ui.container(window)->outer.x, 200));
    assert(near(ui.container(window)->outer.y, 160));

    SDL_Event down{};
    down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    down.button.button = SDL_BUTTON_LEFT;
    down.button.x = sample.gripX;
    down.button.y = sample.gripY;
    assert(ui.processEvent(down));
    SDL_Event motion{};
    motion.type = SDL_EVENT_MOUSE_MOTION;
    motion.motion.x = sample.moveX;
    motion.motion.y = sample.moveY;
    assert(ui.processEvent(motion));
    ui.update();
    const auto actual = ui.container(window)->outer;
    assert(near(actual.x, sample.expected.x));
    assert(near(actual.y, sample.expected.y));
    assert(near(actual.w, sample.expected.w));
    assert(near(actual.h, sample.expected.h));
    const auto placement = ui.element(placed.value)->placement;
    assert(placement.alignX == sample.alignX);
    assert(placement.alignY == sample.alignY);
  }
}
static void resizeCursorTests() {
  UIContext ui;
  auto view = ui.createView("cursors");
  auto window = ui.createContainer(100, 80);
  auto placed =
      ui.addInnerContainer(ui.rootContainer(view), window, {50, 60, 100, 80});
  assert(placed);
  assert(!ui.resizeCursorAt(50, 60));
  assert(ui.setResizable(window, true));
  struct Sample {
    float x, y;
    SDL_SystemCursor shape;
  };
  constexpr Sample samples[] = {
      {50, 60, SDL_SYSTEM_CURSOR_NWSE_RESIZE},
      {100, 60, SDL_SYSTEM_CURSOR_NS_RESIZE},
      {150, 60, SDL_SYSTEM_CURSOR_NESW_RESIZE},
      {150, 100, SDL_SYSTEM_CURSOR_EW_RESIZE},
      {150, 140, SDL_SYSTEM_CURSOR_NWSE_RESIZE},
      {100, 140, SDL_SYSTEM_CURSOR_NS_RESIZE},
      {50, 140, SDL_SYSTEM_CURSOR_NESW_RESIZE},
      {50, 100, SDL_SYSTEM_CURSOR_EW_RESIZE},
  };
  for (const auto &sample : samples)
    assert(ui.resizeCursorAt(sample.x, sample.y) == sample.shape);
  SDL_Event move{};
  move.type = SDL_EVENT_MOUSE_MOTION;
  move.motion.x = 50;
  move.motion.y = 100;
  assert(ui.processEvent(move));
  assert(!ui.resizeCursorAt(100, 100));
  assert(ui.setVisible(placed.value, false));
  assert(!ui.resizeCursorAt(50, 60));
  assert(ui.setVisible(placed.value, true));
  assert(ui.setResizable(window, false));
  assert(!ui.resizeCursorAt(50, 60));
}
static void systemCursorIntegrationTest() {
  if (!SDL_Init(SDL_INIT_VIDEO))
    return;
  SDL_Window *window = SDL_CreateWindow("DuskUI cursor test", 320, 240, 0);
  SDL_Cursor *probe = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_EW_RESIZE);
  if (window && probe) {
    SDL_DestroyCursor(probe);
    {
      UIContext ui;
      auto view = ui.createView("system cursor");
      auto panel = ui.createContainer(100, 80);
      assert(ui.addInnerContainer(ui.rootContainer(view), panel,
                                  {50, 60, 100, 80}));
      assert(ui.setResizable(panel, true));
      SDL_Event move{};
      move.type = SDL_EVENT_MOUSE_MOTION;
      move.motion.x = 50;
      move.motion.y = 100;
      assert(ui.processEvent(move, window));
      assert(SDL_GetCursor() && SDL_GetCursor() != SDL_GetDefaultCursor());
      auto *resizeCursor = SDL_GetCursor();
      auto unrelated = ui.createContainer(80, 80);
      assert(ui.addInnerContainer(ui.rootContainer(view), unrelated,
                                  {200, 60, 80, 80}));
      const auto unrelatedElement = ui.container(unrelated)->placement;
      // Per-frame updates to other controls must not undo resize hover.
      assert(ui.setVisible(unrelatedElement, false));
      assert(SDL_GetCursor() == resizeCursor);
      assert(ui.setEnabled(unrelatedElement, false));
      assert(ui.setResizable(unrelated, true));
      assert(ui.setResizable(unrelated, false));
      for (int frame = 0; frame < 3; ++frame) {
        assert(ui.setVisible(unrelatedElement, false));
        assert(ui.setEnabled(unrelatedElement, false));
        ui.update();
        assert(SDL_GetCursor() == resizeCursor);
      }
      const auto panelElement = ui.container(panel)->placement;
      assert(ui.setVisible(panelElement, false));
      assert(SDL_GetCursor() == SDL_GetDefaultCursor());
      assert(ui.setVisible(panelElement, true));
      assert(SDL_GetCursor() == resizeCursor);
      assert(ui.setEnabled(panelElement, false));
      assert(SDL_GetCursor() == SDL_GetDefaultCursor());
      assert(ui.setEnabled(panelElement, true));
      assert(SDL_GetCursor() == resizeCursor);
      assert(ui.setResizable(panel, false));
      assert(SDL_GetCursor() == SDL_GetDefaultCursor());
      assert(ui.setResizable(panel, true));
      assert(SDL_GetCursor() == resizeCursor);
      SDL_Event press{};
      press.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
      press.button.button = SDL_BUTTON_LEFT;
      press.button.x = move.motion.x;
      press.button.y = move.motion.y;
      assert(ui.processEvent(press, window));
      move.motion.x = 40;
      assert(ui.processEvent(move, window));
      assert(ui.setVisible(unrelatedElement, true));
      assert(SDL_GetCursor() == resizeCursor);
      // Hiding the resized panel cancels capture and restores the arrow.
      assert(ui.setVisible(panelElement, false));
      assert(SDL_GetCursor() == SDL_GetDefaultCursor());
      press.type = SDL_EVENT_MOUSE_BUTTON_UP;
      press.button.x = move.motion.x;
      ui.processEvent(press, window);
      assert(ui.setVisible(panelElement, true));
      SDL_Event leave{};
      leave.type = SDL_EVENT_WINDOW_MOUSE_LEAVE;
      ui.processEvent(leave, window);
      assert(SDL_GetCursor() == SDL_GetDefaultCursor());
      assert(ui.setVisible(unrelatedElement, true));
      assert(SDL_GetCursor() == SDL_GetDefaultCursor());
      move.motion.x = 100;
      move.motion.y = 100;
      ui.processEvent(move, window);
      assert(SDL_GetCursor() == SDL_GetDefaultCursor());
    }
  } else if (probe) {
    SDL_DestroyCursor(probe);
  }
  if (window)
    SDL_DestroyWindow(window);
  SDL_QuitSubSystem(SDL_INIT_VIDEO);
}
static void dragTests() {
  UIContext ui;
  auto view = ui.createView("drag");
  auto root = ui.rootContainer(view);
  auto window = ui.createContainer(120, 100);
  auto placement = ui.addInnerContainer(root, window, {50, 50, 120, 100});
  assert(placement);
  ui.setMargins(window, {36, 0, 0, 0});
  auto close = ui.addButton(window, ui.createButton("X", 7), Layer::Outer,
                            {90, 8, 22, 22});
  assert(close);
  SDL_Event down{};
  down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  down.button.button = SDL_BUTTON_LEFT;
  down.button.x = 70;
  down.button.y = 65;
  SDL_Event move{};
  move.type = SDL_EVENT_MOUSE_MOTION;
  move.motion.x = 95;
  move.motion.y = 85;
  SDL_Event up{};
  up.type = SDL_EVENT_MOUSE_BUTTON_UP;
  up.button.button = SDL_BUTTON_LEFT;
  up.button.x = move.motion.x;
  up.button.y = move.motion.y;

  assert(!ui.processEvent(down)); // Disabled by default.
  ui.processEvent(move);
  assert(near(ui.container(window)->outer.x, 50));
  assert(ui.setDraggable(window, true));
  assert(ui.processEvent(down));
  assert(ui.processEvent(move));
  ui.update();
  assert(near(ui.container(window)->outer.x, 75));
  assert(near(ui.container(window)->outer.y, 70));
  assert(ui.processEvent(up));
  move.motion.x = 115;
  move.motion.y = 105;
  ui.processEvent(move);
  ui.update();
  assert(near(ui.container(window)->outer.x, 75)); // Released capture.

  down.button.x = 170;
  down.button.y = 87; // Close button in the top bar.
  up.button.x = down.button.x;
  up.button.y = down.button.y;
  assert(ui.processEvent(down));
  assert(ui.processEvent(up));
  bool clicked = false;
  for (const auto &event : ui.drainEvents())
    clicked |= event.type == UIEventType::Click && event.actionId == 7;
  assert(clicked && near(ui.container(window)->outer.x, 75));

  assert(ui.setDragRegion(window, {20, 40, 40, 20}));
  down.button.x = 105;
  down.button.y = 90; // Old top bar no longer starts a drag.
  assert(!ui.processEvent(down));
  down.button.y = 120; // Within the custom region (outer y + 40).
  assert(ui.processEvent(down));
  auto other = ui.createView("other");
  assert(ui.changeView(other)); // Switching views cancels capture.
  move.motion.x = 200;
  move.motion.y = 200;
  ui.processEvent(move);
  assert(ui.changeView(view));
  ui.update();
  assert(near(ui.container(window)->outer.x, 75));

  ui.setResizable(window, true);
  down.button.x = 194;
  down.button.y = 169; // Bottom-right grip takes precedence over dragging.
  assert(ui.processEvent(down));
  move.motion.x = 204;
  move.motion.y = 179;
  assert(ui.processEvent(move));
  ui.update();
  assert(near(ui.container(window)->outer.x, 75));
  assert(near(ui.container(window)->outer.y, 70));
  assert(ui.container(window)->outer.w > 120);
  up.button.x = move.motion.x;
  up.button.y = move.motion.y;
  assert(ui.processEvent(up));
}
static void inputTests() {
  UIContext ui;
  auto v = ui.createView("input");
  auto root = ui.rootContainer(v);
  auto bottom = ui.addButton(root, ui.createButton("bottom", 1), Layer::Inner,
                             {0, 0, 80, 40});
  auto top = ui.addButton(root, ui.createButton("top", 2), Layer::Outer,
                          {0, 0, 80, 40});
  assert(bottom && top);
  assert(ui.hitTest(10, 10) == top.value);
  ui.setEnabled(top.value, false);
  assert(ui.hitTest(10, 10) == bottom.value);
  ui.setVisible(bottom.value, false);
  assert(!ui.hitTest(10, 10).valid());
  ui.setVisible(bottom.value, true);
  ui.setEnabled(top.value, true);
  SDL_Event down{};
  down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  down.button.button = SDL_BUTTON_LEFT;
  down.button.x = 10;
  down.button.y = 10;
  assert(ui.processEvent(down));
  SDL_Event up{};
  up.type = SDL_EVENT_MOUSE_BUTTON_UP;
  up.button.button = SDL_BUTTON_LEFT;
  up.button.x = 10;
  up.button.y = 10;
  assert(ui.processEvent(up));
  auto events = ui.drainEvents();
  bool clicked = false;
  for (auto &e : events)
    if (e.type == UIEventType::Click && e.actionId == 2)
      clicked = true;
  assert(clicked);
  auto input = ui.createInput();
  auto field = ui.addInput(root, input, Layer::Inner, {100, 0, 200, 40});
  assert(field);
  down.button.x = 110;
  up.button.x = 110;
  ui.processEvent(down);
  ui.processEvent(up);
  ui.buildRenderCommands();
  bool caretWithinField = false;
  for (const auto &command : ui.commands()) {
    if (command.type != CommandType::DrawText || !command.editable)
      continue;
    const Rect fieldRect = ui.element(field.value)->rect;
    caretWithinField =
        command.rect.y + 3 >= fieldRect.y &&
        command.rect.y + command.rect.h - 3 <= fieldRect.y + fieldRect.h;
  }
  assert(caretWithinField);
  SDL_Event text{};
  text.type = SDL_EVENT_TEXT_INPUT;
  text.text.text = "abc";
  assert(ui.processEvent(text));
  assert(ui.input(input)->text == "abc");
  SDL_Event key{};
  key.type = SDL_EVENT_KEY_DOWN;
  key.key.key = SDLK_BACKSPACE;
  assert(ui.processEvent(key));
  assert(ui.input(input)->text == "ab");
  assert(ui.setInputText(input, "a\xC3\xA9" "bc"));
  key.key.mod = SDL_KMOD_CTRL;
  key.key.key = SDLK_A;
  assert(ui.processEvent(key));
  assert(ui.input(input)->anchor == 0 &&
         ui.input(input)->cursor == ui.input(input)->text.size());
  char *previousClipboard = SDL_GetClipboardText();
  const std::string savedClipboard = previousClipboard ? previousClipboard : "";
  SDL_free(previousClipboard);
  if (SDL_SetClipboardText("clipboard available")) {
    key.key.key = SDLK_C;
    assert(ui.processEvent(key));
    char *copied = SDL_GetClipboardText();
    assert(copied && std::string(copied) == "a\xC3\xA9" "bc");
    SDL_free(copied);
    key.key.key = SDLK_X;
    assert(ui.processEvent(key));
    assert(ui.input(input)->text.empty());
    key.key.key = SDLK_V;
    assert(ui.processEvent(key));
    assert(ui.input(input)->text == "a\xC3\xA9" "bc");
    assert(SDL_SetClipboardText("one\ntwo"));
    key.key.key = SDLK_A;
    assert(ui.processEvent(key));
    key.key.key = SDLK_V;
    assert(ui.processEvent(key));
    assert(ui.input(input)->text == "one two");
    assert(SDL_SetClipboardText(savedClipboard.c_str()));
  }
  assert(ui.remove(field.value));
  assert(!ui.input(input));
}
static void textboxTests() {
  UIContext ui;
  auto root = ui.rootContainer(ui.createView("textbox"));
  Style style;
  style.backgroundType = BackgroundType::SolidColor;
  style.text = Color(.6f, .8f, 1.f, 1.f);
  auto box = ui.createTextbox("Write here", 77);
  assert(ui.setTextboxStyle(box, ui.createStyle(style)));
  assert(ui.setTextboxText(box, "one\ntwo"));
  auto placed = ui.addTextbox(root, box, Layer::Inner, {10, 20, 220, 100});
  assert(placed);
  SDL_Event down{};
  down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  down.button.button = SDL_BUTTON_LEFT;
  down.button.x = 20;
  down.button.y = 30;
  assert(ui.processEvent(down));
  SDL_Event up{};
  up.type = SDL_EVENT_MOUSE_BUTTON_UP;
  up.button.button = SDL_BUTTON_LEFT;
  up.button.x = 20;
  up.button.y = 30;
  assert(ui.processEvent(up));
  ui.buildRenderCommands();
  bool drewMultiline = false;
  for (const auto &command : ui.commands()) {
    if (command.type != CommandType::DrawText || !command.multiline)
      continue;
    assert(command.editable && command.textbox == box);
    assert(command.text == "one\ntwo");
    assert(near(command.rect.x, 15) && near(command.rect.y, 25));
    assert(near(command.color.green(), .8f));
    drewMultiline = true;
  }
  assert(drewMultiline);
  SDL_Event key{};
  key.type = SDL_EVENT_KEY_DOWN;
  key.key.key = SDLK_RETURN;
  assert(ui.processEvent(key));
  assert(ui.textbox(box)->text == "one\ntwo\n");
  SDL_Event text{};
  text.type = SDL_EVENT_TEXT_INPUT;
  text.text.text = "third";
  assert(ui.processEvent(text));
  assert(ui.textbox(box)->text == "one\ntwo\nthird");
  key.key.key = SDLK_UP;
  assert(ui.processEvent(key));
  assert(ui.textbox(box)->cursor == 7);
  key.key.mod = SDL_KMOD_SHIFT;
  assert(ui.processEvent(key));
  assert(ui.textbox(box)->cursor == 3 && ui.textbox(box)->anchor == 7);
  key.key.mod = 0;
  key.key.key = SDLK_BACKSPACE;
  assert(ui.processEvent(key));
  assert(ui.textbox(box)->text == "one\nthird");
  key.key.mod = SDL_KMOD_CTRL;
  key.key.key = SDLK_A;
  assert(ui.processEvent(key));
  assert(ui.textbox(box)->anchor == 0 &&
         ui.textbox(box)->cursor == ui.textbox(box)->text.size());
  char *previousClipboard = SDL_GetClipboardText();
  const std::string savedClipboard = previousClipboard ? previousClipboard : "";
  SDL_free(previousClipboard);
  if (SDL_SetClipboardText("clipboard available")) {
    key.key.key = SDLK_C;
    assert(ui.processEvent(key));
    char *copied = SDL_GetClipboardText();
    assert(copied && std::string(copied) == "one\nthird");
    SDL_free(copied);
    key.key.key = SDLK_X;
    assert(ui.processEvent(key));
    assert(ui.textbox(box)->text.empty());
    assert(SDL_SetClipboardText("alpha\r\nbeta"));
    key.key.key = SDLK_V;
    assert(ui.processEvent(key));
    assert(ui.textbox(box)->text == "alpha\nbeta");
    assert(SDL_SetClipboardText(savedClipboard.c_str()));
  }
  key.key.mod = SDL_KMOD_CTRL;
  key.key.key = SDLK_RETURN;
  assert(ui.processEvent(key));
  bool submitted = false, changed = false;
  for (const auto &event : ui.drainEvents()) {
    submitted |= event.type == UIEventType::Submit && event.actionId == 77 &&
                 event.source.type == ComponentType::Textbox;
    changed |= event.type == UIEventType::ValueChanged && event.actionId == 77;
  }
  assert(submitted && changed);
  assert(ui.remove(placed.value));
  assert(!ui.textbox(box));
}
static void pointerTextSelectionTest() {
  GraphicsContext gpu;
  const auto root = std::filesystem::path(DUSKUI_TEST_ASSET_ROOT);
  if (!gpu.init(256, 180, root / "external/duskgpu/shaders"))
    return;
  UIContext ui;
  ui.setViewport(256, 180);
  auto resources = loadUIJson(ui, root / "assets/ui/demo.json",
                              {.renderer = &gpu.renderer(),
                               .spriteDirectory = DUSKUI_TEST_SPRITE_ROOT});
  assert(resources);
  auto parent = ui.rootContainer(ui.createView("pointer selection"));
  auto input = ui.createInput();
  assert(ui.setInputFont(input, resources.document.glyphFont));
  assert(ui.setInputText(input, "abcd"));
  assert(ui.addInput(parent, input, Layer::Inner, {10, 10, 150, 40}));
  auto box = ui.createTextbox();
  assert(ui.setTextboxFont(box, resources.document.glyphFont));
  assert(ui.setTextboxText(box, "hello\nworld"));
  assert(ui.addTextbox(parent, box, Layer::Inner, {10, 70, 200, 80}));
  auto frame = gpu.renderer().begin();
  assert(frame);
  auto &target = frame->getSwapchainTarget();
  target.clear().color(Color(0, 0, 0, 1)).beginPass();
  ui.buildRenderCommands();
  ui.submitRenderCommands(gpu.renderer(), *frame, target,
                          gpu.renderer().textures());
  target.endPass();
  assert(gpu.renderer().render(*frame));
  SDL_Keymod previousMods = SDL_GetModState();
  SDL_SetModState(SDL_KMOD_NONE);
  SDL_Event down{};
  down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  down.button.button = SDL_BUTTON_LEFT;
  down.button.x = 15 + gpu.renderer().measureTextGlyphs("ab").w;
  down.button.y = 25;
  assert(ui.processEvent(down));
  assert(ui.input(input)->cursor == 2 && ui.input(input)->anchor == 2);
  SDL_Event motion{};
  motion.type = SDL_EVENT_MOUSE_MOTION;
  motion.motion.x = 15 + gpu.renderer().measureTextGlyphs("abcd").w;
  motion.motion.y = 25;
  assert(ui.processEvent(motion));
  assert(ui.input(input)->cursor == 4 && ui.input(input)->anchor == 2);
  SDL_Event up{};
  up.type = SDL_EVENT_MOUSE_BUTTON_UP;
  up.button.button = SDL_BUTTON_LEFT;
  up.button.x = motion.motion.x;
  up.button.y = motion.motion.y;
  assert(ui.processEvent(up));
  SDL_SetModState(SDL_KMOD_SHIFT);
  down.button.x = 15 + gpu.renderer().measureTextGlyphs("a").w;
  assert(ui.processEvent(down));
  up.button.x = down.button.x;
  assert(ui.processEvent(up));
  assert(ui.input(input)->cursor == 1 && ui.input(input)->anchor == 2);
  SDL_SetModState(SDL_KMOD_NONE);
  const float lineHeight = gpu.renderer().measureTextGlyphs("M").h;
  down.button.x = 15 + gpu.renderer().measureTextGlyphs("he").w;
  down.button.y = 75 + lineHeight * .5f;
  assert(ui.processEvent(down));
  assert(ui.textbox(box)->cursor == 2 && ui.textbox(box)->anchor == 2);
  motion.motion.x = 15 + gpu.renderer().measureTextGlyphs("wor").w;
  motion.motion.y = 75 + lineHeight * 1.5f;
  assert(ui.processEvent(motion));
  assert(ui.textbox(box)->cursor == 9 && ui.textbox(box)->anchor == 2);
  up.button.x = motion.motion.x;
  up.button.y = motion.motion.y;
  assert(ui.processEvent(up));
  SDL_SetModState(previousMods);
  gpu.destroy();
}
static void fittedInputTests() {
  GraphicsContext gpu;
  const auto root = std::filesystem::path(DUSKUI_TEST_ASSET_ROOT);
  if (!gpu.init(256, 180, root / "external/duskgpu/shaders"))
    return;
  auto &renderer = gpu.renderer();
  auto &texts = renderer.texts();
  const auto font = texts.loadFont(
      "fitted-input", (root / "external/duskgpu/assets/AvQest.ttf").string(),
      18);
  assert(font != INVALID_FONT && texts.createAtlas(font));
  auto referenceAtlas = texts.createAtlas("fitted-reference", font);
  const auto highFont = texts.loadFont("fitted-high",
      (root / "external/duskgpu/assets/AvQest.ttf").string(), 128);
  const auto highAtlas = texts.createAtlas("fitted-high", highFont);
  assert(highAtlas != INVALID_FONT_ATLAS);
  const auto defaultMetrics = renderer.measureTextGlyphs("Meahuned Dagon");
  assert(referenceAtlas != INVALID_FONT_ATLAS);
  UIContext ui;
  ui.setViewport(256, 180);
  const auto view = ui.createView("fitted fields");
  const auto parent = ui.rootContainer(view);
  Style transparent;
  transparent.noBackground = true;
  const auto fieldStyle = ui.createStyle(transparent);
  std::vector<InputId> fields;
  const Rect rectangles[] = {
      {10, 10, 18, 12}, {10, 40, 36, 24}, {10, 80, 18, 12},
      {10, 110, 110, 60}};
  for (size_t i = 0; i < 4; ++i) {
    const auto field = ui.createInput();
    assert(ui.setInputStyle(field, fieldStyle));
    assert(!ui.input(field)->autoFit);
    assert(ui.setInputText(field, i == 2 ? "1234567890" : "10"));
    assert(ui.setInputAutoFit(field, true));
    assert(ui.addInput(
        parent, field, Layer::Inner,
        {rectangles[i].x, rectangles[i].y, rectangles[i].w, rectangles[i].h}));
    fields.push_back(field);
  }
  assert(!ui.setInputAutoFit({}, true));
  assert(!ui.setInputFontAtlas({}, highAtlas));
  assert(!ui.setInputFontAtlas(fields[0], -2));
  const auto format = gpu.getDevice().getSwapchainTextureFormat();
  if (format != SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM &&
      format != SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM)
    return;
  auto *device = gpu.getDevice().pointer();
  // Compare the complete small value to an independently fitted named atlas,
  // at native and double-density rendering. A fixed-size clipped glyph fails.
  for (bool highResolution : {false, true}) {
  if (highResolution) referenceAtlas = highAtlas;
  for (const auto field : fields) {
    assert(ui.setInputFontAtlas(field, highResolution ? highAtlas : INVALID_FONT_ATLAS));
    assert(ui.input(field)->fontAtlas == (highResolution ? highAtlas : INVALID_FONT_ATLAS));
  }
  const auto measure = [&](std::string_view text) {
    return renderer.measureTextGlyphsFromAtlas(referenceAtlas, text);
  };
  for (int density : {1, 2}) {
    assert(ui.changeView(view));
    ui.buildRenderCommands();
    for (const auto &command : ui.commands())
      if (command.type == CommandType::DrawText && command.input.valid())
        assert(command.fontAtlas == (highResolution ? highAtlas : INVALID_FONT_ATLAS));
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = format;
    info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    info.width = 256 * density;
    info.height = 180 * density;
    info.layer_count_or_depth = info.num_levels = 1;
    auto *output = SDL_CreateGPUTexture(device, &info);
    assert(output);
    SDL_GPUTransferBufferCreateInfo transferInfo{};
    transferInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    transferInfo.size = info.width * info.height * 8;
    auto *download = SDL_CreateGPUTransferBuffer(device, &transferInfo);
    assert(download);
    auto *commands = SDL_AcquireGPUCommandBuffer(device);
    assert(commands);
    Frame frame(commands, nullptr, info.width, info.height);
    Target target(commands, output, info.width, info.height);
    target.clear().color(Color::black()).beginPass();
    assert(renderer.changeSamplerMode(SamplerMode::Nearest));
    ui.submitRenderCommands(renderer, frame, target, renderer.textures());
    assert(renderer.getSamplerMode() == SamplerMode::Nearest);
    assert(renderer.changeSamplerMode(SamplerMode::Linear));
    target.endPass();
    // Render the reference at identical pixel coordinates in a second target.
    // Translating highly downsampled glyphs changes interpolation rounding.
    auto *referenceOutput = SDL_CreateGPUTexture(device, &info);
    assert(referenceOutput);
    Target referenceTarget(commands, referenceOutput, info.width, info.height);
    referenceTarget.clear().color(Color::black()).beginPass();
    for (size_t i = 0; i < fields.size(); ++i) {
      const auto r = rectangles[i];
      const float inset = std::min(r.w, r.h) * .1f;
      const auto size = measure(ui.input(fields[i])->text);
      const float w = (r.w - inset * 2) * density;
      const float h = (r.h - inset * 2) * density;
      const float factor =
          std::min((w - std::min(1.f, w * .1f)) / size.w, h / size.h);
      renderer.drawTextGlyphsFromAtlas(
          frame, referenceTarget, referenceAtlas, ui.input(fields[i])->text,
          {(r.x + inset) * density,
           (r.y + inset) * density + (h - size.h * factor) / 2, size.w * factor,
           size.h * factor});
      assert(ui.input(fields[i])->scrollX == 0);
    }
    referenceTarget.endPass();
    auto *copy = SDL_BeginGPUCopyPass(commands);
    assert(copy);
    SDL_GPUTextureRegion region{};
    region.texture = output;
    region.w = info.width;
    region.h = info.height;
    region.d = 1;
    SDL_GPUTextureTransferInfo transfer{};
    transfer.transfer_buffer = download;
    SDL_DownloadFromGPUTexture(copy, &region, &transfer);
    region.texture = referenceOutput;
    transfer.offset = info.width * info.height * 4;
    SDL_DownloadFromGPUTexture(copy, &region, &transfer);
    SDL_EndGPUCopyPass(copy);
    assert(frame.submit() && SDL_WaitForGPUIdle(device));
    const auto *pixels = static_cast<const Uint8 *>(
        SDL_MapGPUTransferBuffer(device, download, false));
    assert(pixels);
    for (const auto r : rectangles) {
      unsigned ink = 0;
      for (int y = int(r.y * density); y < int((r.y + r.h) * density); ++y)
        for (int x = int(r.x * density); x < int((r.x + r.w) * density); ++x) {
          const size_t a = (y * info.width + x) * 4;
          const size_t b = a + info.width * info.height * 4;
          for (size_t channel = 0; channel < 4; ++channel)
            assert(std::abs(int(pixels[a + channel]) -
                            int(pixels[b + channel])) <= 2);
          ink += pixels[a] > 32;
        }
      assert(ink > 0);
    }
    SDL_UnmapGPUTransferBuffer(device, download);
    SDL_ReleaseGPUTransferBuffer(device, download);
    SDL_ReleaseGPUTexture(device, output);
    SDL_ReleaseGPUTexture(device, referenceOutput);
    // Pointer positions use the scaled glyph advances, including after zoom.
    const auto r = rectangles[0];
    const float inset = r.h * .1f;
    const float factor = (r.h - 2 * inset) / measure("10").h;
    SDL_Event down{};
    down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    down.button.button = SDL_BUTTON_LEFT;
    down.button.x = r.x + inset + measure("1").w * factor;
    down.button.y = r.y + r.h / 2;
    assert(ui.processEvent(down));
    assert(ui.input(fields[0])->cursor == 1 &&
           ui.input(fields[0])->anchor == 1);
    SDL_Event up = down;
    up.type = SDL_EVENT_MOUSE_BUTTON_UP;
    assert(ui.processEvent(up));
  }
  }
  assert(renderer.measureTextGlyphs("Meahuned Dagon").w == defaultMetrics.w);
  for (const auto field : fields) assert(ui.setInputFontAtlas(field, INVALID_FONT_ATLAS));
}
static void comboIndicatorTests() {
  UIContext ui;
  ui.setViewport(300, 240);
  auto root = ui.rootContainer(ui.createView("combo indicators"));
  Style solid;
  solid.backgroundType = BackgroundType::SolidColor;
  solid.comboIndicatorColor = Color(.8f, .5f, .2f, 1);
  auto solidStyle = ui.createStyle(solid);
  auto solidCombo = ui.createCombo({"A long selected option"});
  assert(ui.setComboStyle(solidCombo, solidStyle));
  assert(ui.addCombo(root, solidCombo, Layer::Inner, {20, 20, 120, 32}));
  assert(ui.addCombo(root, ui.createCombo({"Default"}), Layer::Inner,
                     {20, 60, 120, 32}));
  auto background = ui.createResource(INVALID_TEXTURE_ID, {});
  auto icon = ui.createResource(INVALID_TEXTURE_ID, {});
  Style sprite;
  sprite.backgroundType = BackgroundType::Texture;
  sprite.resource = background;
  sprite.comboIndicatorResource = icon;
  auto spriteCombo = ui.createCombo({"Sprite"});
  assert(ui.setComboStyle(spriteCombo, ui.createStyle(sprite)));
  assert(ui.addCombo(root, spriteCombo, Layer::Inner, {20, 100, 120, 32}));
  Style nine;
  nine.backgroundType = BackgroundType::NineSlice;
  nine.nineSlice.resource = background;
  nine.comboIndicatorResource = icon;
  auto nineCombo = ui.createCombo({"Nine slice"});
  assert(ui.setComboStyle(nineCombo, ui.createStyle(nine)));
  assert(ui.addCombo(root, nineCombo, Layer::Inner, {20, 140, 120, 32}));
  auto input = ui.createInput("Input");
  assert(ui.addInput(root, input, Layer::Inner, {20, 180, 120, 32}));
  ui.buildRenderCommands();
  int solidLines = 0, defaultLines = 0, icons = 0;
  for (const auto &command : ui.commands()) {
    if (command.type == CommandType::DrawLine) {
      if (command.rect.y < 60) {
        ++solidLines;
        assert(near(command.color.red(), .8f));
        assert(near(command.color.green(), .5f));
        assert(command.rect.x >= 120 && command.rect.x <= 136);
        assert(command.rect.h > 0 && command.rect.w != 0);
      } else {
        ++defaultLines;
        assert(command.rect.y < 100);
      }
    }
    if (command.type == CommandType::DrawSprite && command.resource == icon) {
      ++icons;
      assert(near(command.rect.x, 124) && near(command.rect.w, 12));
      assert(near(command.rect.y, icons == 1 ? 110 : 150));
    }
    if (command.type == CommandType::DrawText &&
        command.text == "A long selected option")
      assert(command.rect.x + command.rect.w <= 121);
  }
  assert(solidLines == 2 && defaultLines == 2 && icons == 2);
}
static void comboSpriteIndicatorSizingTests() {
  struct Case {
    Rect source;
    float width, height, expectedWidth, expectedHeight;
  };
  for (auto type : {BackgroundType::Texture, BackgroundType::NineSlice}) {
    for (const auto &test : {
             Case{{0, 96, 24, 24}, 240, 42, 34, 34},
             Case{{0, 0, 24, 12}, 240, 42, 34, 17},
             Case{{0, 0, 12, 24}, 240, 42, 17, 34},
             Case{{0, 96, 24, 24}, 16, 12, 4, 4}}) {
      UIContext ui;
      auto root = ui.rootContainer(ui.createView("sprite indicator sizing"));
      auto icon = ui.createResource(1, test.source);
      Style style;
      style.backgroundType = type;
      style.comboIndicatorResource = icon;
      auto combo = ui.createCombo({"Selected scene"});
      assert(ui.setComboStyle(combo, ui.createStyle(style)));
      assert(ui.addCombo(root, combo, Layer::Inner,
                         {20, 20, test.width, test.height}));
      ui.buildRenderCommands();
      bool found = false;
      for (const auto &command : ui.commands()) {
        if (command.type == CommandType::DrawSprite && command.resource == icon) {
          found = true;
          assert(near(command.rect.w, test.expectedWidth));
          assert(near(command.rect.h, test.expectedHeight));
          assert(near(command.rect.x + command.rect.w, 20 + test.width - 4));
          assert(near(command.rect.y + command.rect.h / 2, 20 + test.height / 2));
        }
        if (command.type == CommandType::DrawText && command.text == "Selected scene")
          assert(command.rect.x + command.rect.w <=
                 20 + test.width - test.expectedWidth - 7);
      }
      assert(found);
    }
  }
}
static void comboPopupSkinTests() {
  for (auto type : {BackgroundType::SolidColor, BackgroundType::Texture,
                    BackgroundType::NineSlice}) {
    UIContext ui;
    ui.setViewport(400, 300);
    auto root = ui.rootContainer(ui.createView("combo popup skin"));
    auto skin = ui.createResource(1, {0, 0, 24, 24});
    auto arrow = ui.createResource(1, {24, 0, 24, 24});
    Style style;
    style.backgroundType = type;
    style.resource = skin;
    style.nineSlice.resource = skin;
    style.comboIndicatorResource = arrow;
    style.normal = Color(.1f, .2f, .3f, 1);
    style.hover = Color(.2f, .3f, .4f, 1);
    style.focused = Color(.3f, .4f, .5f, 1);
    style.pressed = Color(.4f, .5f, .6f, 1);
    style.text = Color(.9f, .8f, .7f, 1);
    auto combo = ui.createCombo({"Forest", "Cave", "Town"}, 91);
    assert(ui.setComboStyle(combo, ui.createStyle(style)));
    assert(ui.addCombo(root, combo, Layer::Inner, {20, 20, 240, 40}));
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = 30;
    event.button.y = 30;
    assert(ui.processEvent(event));
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    assert(ui.processEvent(event));
    event = {};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = SDLK_DOWN;
    assert(ui.processEvent(event));
    assert(ui.combo(combo)->selected == 0 && ui.combo(combo)->highlighted == 1);
    ui.buildRenderCommands();
    int rows = 0, labels = 0, skins = 0, arrows = 0;
    const Color rowColors[]{style.focused, style.hover, style.normal};
    for (const auto &command : ui.commands()) {
      if (command.type == CommandType::DrawNineSlice ||
          command.type == CommandType::DrawSprite) {
        assert(command.rect.y < 60); // No popup option repeats the skin/arrow.
        skins += command.type == CommandType::DrawNineSlice || command.resource == skin;
        arrows += command.type == CommandType::DrawSprite && command.resource == arrow;
      }
      if (command.type == CommandType::DrawRect && near(command.rect.x, 21) &&
          command.rect.y >= 60) {
        assert(rows < 3);
        assert(near(command.color.red(), rowColors[rows].red()));
        assert(near(command.color.green(), rowColors[rows].green()));
        assert(near(command.color.blue(), rowColors[rows].blue()));
        ++rows;
      }
      if (command.type == CommandType::DrawText && command.rect.y >= 60) {
        assert(labels < 3);
        assert(command.text == ui.combo(combo)->items[labels]);
        assert(near(command.color.red(), style.text.red()));
        ++labels;
      }
    }
    assert(rows == 3 && labels == 3);
    assert(skins == (type == BackgroundType::SolidColor ? 0 : 1));
    assert(arrows == (type == BackgroundType::SolidColor ? 0 : 1));
    event = {};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = 30;
    event.button.y = 150;
    assert(ui.processEvent(event));
    ui.buildRenderCommands();
    bool pressed = false;
    for (const auto &command : ui.commands())
      if (command.type == CommandType::DrawRect && near(command.rect.x, 21) &&
          near(command.rect.y, 141)) {
        pressed = true;
        assert(near(command.color.red(), style.pressed.red()));
      }
    assert(pressed);
  }
}
static void comboPopupTests() {
  UIContext ui;
  ui.setViewport(400, 400);
  auto root = ui.rootContainer(ui.createView("combo popup"));
  auto behind = ui.addButton(root, ui.createButton("Behind", 9), Layer::Outer,
                             {20, 54, 120, 120});
  assert(behind);
  auto combo = ui.createCombo({"Choice 0", "Choice 1", "Choice 2", "Choice 3",
                               "Choice 4", "Choice 5", "Choice 6"},
                              77);
  auto placed = ui.addCombo(root, combo, Layer::Inner, {20, 30, 120, 24});
  assert(placed && ui.combo(combo)->visibleLines == 5);
  auto click = [&](float x, float y) {
    SDL_Event down{};
    down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    down.button.button = SDL_BUTTON_LEFT;
    down.button.x = x;
    down.button.y = y;
    assert(ui.processEvent(down));
    SDL_Event up{};
    up.type = SDL_EVENT_MOUSE_BUTTON_UP;
    up.button.button = SDL_BUTTON_LEFT;
    up.button.x = x;
    up.button.y = y;
    assert(ui.processEvent(up));
  };
  click(25, 40);
  assert(ui.combo(combo)->open && ui.hitTest(25, 60) == placed.value);
  assert(ui.hitTest(25, 60) != behind.value);
  ui.buildRenderCommands();
  int popupOptions = 0;
  for (const auto &command : ui.commands())
    if (command.type == CommandType::DrawText &&
        command.text.starts_with("Choice ") && command.rect.y >= 54)
      ++popupOptions;
  assert(popupOptions == 5);
  for (const auto &event : ui.drainEvents())
    assert(event.type != UIEventType::ValueChanged);

  SDL_Event motion{};
  motion.type = SDL_EVENT_MOUSE_MOTION;
  motion.motion.x = 25;
  motion.motion.y = 60;
  assert(ui.processEvent(motion));
  SDL_Event wheel{};
  wheel.type = SDL_EVENT_MOUSE_WHEEL;
  wheel.wheel.y = -1;
  assert(ui.processEvent(wheel));
  assert(ui.combo(combo)->firstVisible == 1);
  click(25, 54 + 4 * 24 + 12);
  assert(!ui.combo(combo)->open && ui.combo(combo)->selected == 5);
  bool changed = false;
  for (const auto &event : ui.drainEvents())
    changed |= event.type == UIEventType::ValueChanged && event.actionId == 77;
  assert(changed);

  click(25, 40);
  assert(ui.combo(combo)->open && ui.combo(combo)->firstVisible == 2);
  SDL_Event key{};
  key.type = SDL_EVENT_KEY_DOWN;
  key.key.key = SDLK_ESCAPE;
  assert(ui.processEvent(key));
  assert(!ui.combo(combo)->open);

  auto shortCombo = ui.createCombo({"A", "B", "C", "D"}, 78, 2);
  auto shortPlaced =
      ui.addCombo(root, shortCombo, Layer::Inner, {200, 30, 120, 24});
  assert(shortPlaced && ui.combo(shortCombo)->visibleLines == 2);
  click(205, 40);
  assert(ui.combo(shortCombo)->open);
  assert(ui.hitTest(205, 54 + 2 * 24 + 1) != shortPlaced.value);
  key.key.key = SDLK_DOWN;
  assert(ui.processEvent(key));
  assert(ui.combo(shortCombo)->highlighted == 1);
  key.key.key = SDLK_RETURN;
  assert(ui.processEvent(key));
  assert(ui.combo(shortCombo)->selected == 1 && !ui.combo(shortCombo)->open);
  click(205, 40);
  assert(ui.setVisible(shortPlaced.value, false));
  assert(!ui.combo(shortCombo)->open);

  auto edgeCombo = ui.createCombo({"One", "Two", "Three"}, 79);
  auto edgePlaced =
      ui.addCombo(root, edgeCombo, Layer::Inner, {200, 350, 120, 24});
  assert(edgePlaced);
  click(205, 360);
  assert(ui.combo(edgeCombo)->open);
  assert(ui.hitTest(205, 380) == edgePlaced.value);
  ui.buildRenderCommands();
  int visibleEdgeOptions = 0;
  for (const auto &command : ui.commands())
    if (command.type == CommandType::DrawText && command.text == "One" &&
        command.rect.y >= 374)
      ++visibleEdgeOptions;
  assert(visibleEdgeOptions == 1);
  motion.motion.x = 205;
  motion.motion.y = 380;
  assert(ui.processEvent(motion));
  assert(ui.processEvent(wheel));
  click(205, 380);
  assert(ui.combo(edgeCombo)->selected == 1);
}
static void buttonIconTests() {
  UIContext ui;
  auto view = ui.createView("icon button");
  auto root = ui.rootContainer(view);
  auto button = ui.createButton("Caption", 91);
  Style style;
  style.backgroundType = BackgroundType::SolidColor;
  style.normal = Color(.2f, .3f, .4f, 1);
  assert(ui.setButtonStyle(button, ui.createStyle(style)));
  auto icon = ui.createResource(1, {0, 0, 100, 50});
  assert(!ui.setButtonIcon({}, icon));
  assert(!ui.setButtonIcon(button, ResourceId{12345, 1}));
  assert(ui.setButtonIcon(button, icon));
  assert(ui.addButton(root, button, Layer::Inner, {10, 20, 108, 68}));
  assert(ui.changeView(view));
  ui.buildRenderCommands();
  bool background = false, image = false, caption = false;
  for (const auto &command : ui.commands()) {
    background |= command.type == CommandType::DrawRect &&
                  near(command.rect.x, 10) && near(command.rect.w, 108);
    image |= command.type == CommandType::DrawSprite && command.resource == icon &&
             near(command.rect.x, 14) && near(command.rect.y, 29) &&
             near(command.rect.w, 100) && near(command.rect.h, 50);
    caption |= (command.type == CommandType::DrawText ||
                command.type == CommandType::DrawRasterText) && command.text == "Caption";
  }
  assert(background && image && !caption);
  SDL_Event down{};
  down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  down.button.button = SDL_BUTTON_LEFT;
  down.button.x = 30;
  down.button.y = 30;
  SDL_Event up = down;
  up.type = SDL_EVENT_MOUSE_BUTTON_UP;
  ui.processEvent(down);
  ui.processEvent(up);
  bool clicked = false;
  for (const auto &event : ui.drainEvents())
    clicked |= event.type == UIEventType::Click && event.actionId == 91;
  assert(clicked);
  assert(ui.setButtonEnabled(button, false));
  ui.buildRenderCommands();
  bool disabledIcon = false;
  for (const auto &command : ui.commands())
    disabledIcon |= command.type == CommandType::DrawSprite &&
                    command.resource == icon && command.grayscale;
  assert(disabledIcon);
  // Explicit colors also work without a background and take state priority.
  style.noBackground = true;
  style.iconColors.emplace().hover = Color(1, .78f, .2f, 1);
  style.iconColors->pressed = Color(.5f, .5f, .5f, 1);
  style.iconColors->disabled = Color(.3f, .3f, .3f, 1);
  assert(ui.setButtonStyle(button, ui.createStyle(style)));
  auto iconTint = [&]() {
    ui.buildRenderCommands();
    for (const auto &command : ui.commands())
      if (command.type == CommandType::DrawSprite && command.resource == icon) {
        assert(command.tint && !command.grayscale);
        return *command.tint;
      }
    assert(false); return Color::white();
  };
  assert(near(iconTint().red(), .3f));
  assert(ui.setButtonEnabled(button, true));
  SDL_Event motion{};
  motion.type = SDL_EVENT_MOUSE_MOTION;
  motion.motion.x = motion.motion.y = 30;
  ui.processEvent(motion);
  assert(near(iconTint().green(), .78f));
  ui.processEvent(down);
  assert(near(iconTint().red(), .5f));
  ui.processEvent(up);
  motion.motion.x = motion.motion.y = 200;
  ui.processEvent(motion);
  assert(near(iconTint().red(), 1));
  assert(ui.setButtonIcon(button, {}));
  ui.buildRenderCommands();
  caption = false;
  for (const auto &command : ui.commands())
    caption |= command.type == CommandType::DrawText && command.text == "Caption";
  assert(caption);
}
static void disabledButtonTests() {
  UIContext ui;
  auto root = ui.rootContainer(ui.createView("disabled"));
  auto behind = ui.createButton("Behind", 1);
  assert(ui.addButton(root, behind, Layer::Inner, {10, 10, 100, 40}));
  auto button = ui.createButton("Disabled", 2);
  Style style;
  style.normal = Color(.9f, .3f, .0f, .8f);
  style.text = Color(.0f, .3f, .9f, 1);
  assert(ui.setButtonStyle(button, ui.createStyle(style)));
  auto placed = ui.addButton(root, button, Layer::Outer, {10, 10, 100, 40});
  assert(placed);
  assert(!ui.setButtonEnabled({}, false));
  assert(ui.setButtonEnabled(button, false));
  assert(!ui.button(button)->enabled);
  assert(ui.hitTest(20, 20) == placed.value);
  ui.buildRenderCommands();
  bool grayBackground = false, grayText = false;
  for (const auto &command : ui.commands()) {
    if (command.type == CommandType::DrawRect && near(command.rect.x, 10) &&
        near(command.rect.y, 10) && command.grayscale) {
      grayBackground =
          near(command.color.red(), .4f) && near(command.color.green(), .4f) &&
          near(command.color.blue(), .4f) && near(command.color.alpha(), .8f);
    }
    if (command.type == CommandType::DrawText && command.text == "Disabled")
      grayText = near(command.color.red(), .4f) &&
                 near(command.color.green(), .4f) &&
                 near(command.color.blue(), .4f);
  }
  assert(grayBackground && grayText);

  SDL_Event down{};
  down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  down.button.button = SDL_BUTTON_LEFT;
  down.button.x = 20;
  down.button.y = 20;
  SDL_Event up = down;
  up.type = SDL_EVENT_MOUSE_BUTTON_UP;
  assert(ui.processEvent(down));
  ui.processEvent(up);
  assert(ui.drainEvents().empty());

  SDL_Event key{};
  key.type = SDL_EVENT_KEY_DOWN;
  key.key.key = SDLK_TAB;
  ui.processEvent(key);
  ui.drainEvents();
  ui.processEvent(down);
  ui.processEvent(up);
  assert(ui.drainEvents().empty());
  key.key.key = SDLK_RETURN;
  ui.processEvent(key);
  for (const auto &event : ui.drainEvents())
    assert(event.type != UIEventType::Click || event.actionId != 2);

  assert(ui.setButtonEnabled(button, true));
  ui.processEvent(down);
  ui.processEvent(up);
  bool clicked = false;
  for (const auto &event : ui.drainEvents())
    clicked |= event.type == UIEventType::Click && event.actionId == 2;
  assert(clicked);

  ui.processEvent(down);
  assert(ui.setButtonEnabled(button, false));
  ui.processEvent(up);
  for (const auto &event : ui.drainEvents())
    assert(event.type != UIEventType::Click);

  style.backgroundType = BackgroundType::Texture;
  style.resource = ui.createResource(1, {});
  style.disabledResource = ui.createResource(2, {});
  assert(ui.setButtonStyle(button, ui.createStyle(style)));
  ui.buildRenderCommands();
  bool disabledTexture = false;
  for (const auto &command : ui.commands())
    disabledTexture |= command.type == CommandType::DrawSprite &&
                       command.resource == style.disabledResource && !command.grayscale;
  assert(disabledTexture);

  style.backgroundType = BackgroundType::NineSlice;
  style.nineSlice.resource = style.resource;
  style.disabledResource = {};
  assert(ui.setButtonStyle(button, ui.createStyle(style)));
  ui.buildRenderCommands();
  bool fallbackNineSlice = false;
  for (const auto &command : ui.commands())
    fallbackNineSlice |= command.type == CommandType::DrawNineSlice &&
                         command.nineSlice.resource == style.resource &&
                         !command.grayscale;
  assert(fallbackNineSlice);

  assert(ui.setButtonEnabled(button, true));
  style.hoverResource = style.disabledResource = ui.createResource(3, {});
  style.pressedResource = ui.createResource(4, {});
  assert(ui.setButtonStyle(button, ui.createStyle(style)));
  SDL_Event motion{};
  motion.type = SDL_EVENT_MOUSE_MOTION;
  motion.motion.x = 20;
  motion.motion.y = 20;
  ui.processEvent(motion);
  ui.buildRenderCommands();
  bool hoverNineSlice = false;
  for (const auto &command : ui.commands())
    hoverNineSlice |= command.type == CommandType::DrawNineSlice &&
                      command.nineSlice.resource == style.hoverResource;
  assert(hoverNineSlice);
  ui.processEvent(down);
  ui.buildRenderCommands();
  bool pressedNineSlice = false;
  for (const auto &command : ui.commands())
    pressedNineSlice |= command.type == CommandType::DrawNineSlice &&
                        command.nineSlice.resource == style.pressedResource;
  assert(pressedNineSlice);
}
static void buttonHSVStateTests() {
  for (const auto type : {BackgroundType::Texture, BackgroundType::NineSlice}) {
    UIContext ui;
    ui.setViewport(200, 100);
    const auto root = ui.rootContainer(ui.createView("HSV states"));
    const auto base = ui.createResource(0, {0, 0, 16, 16});
    const auto alternate = ui.createResource(1, {0, 0, 16, 16});
    Style style;
    style.backgroundType = type;
    style.resource = base;
    style.nineSlice = {base, 2, 2, 2, 2, 4, 4, 4, 4};
    style.hoverHSV = HSVFilter{120, 1, 1};
    style.pressedHSV = HSVFilter{0, 1, 1.2f};
    style.focusedHSV = HSVFilter{-120, .5f, .8f};
    style.disabledHSV = HSVFilter{0, 0, 1};
    // HSV takes precedence even if a code-defined style also has a variant.
    style.hoverResource = alternate;
    const auto sid = ui.createStyle(style);
    const auto button = ui.createButton("caption");
    assert(ui.setButtonStyle(button, sid));
    const auto placed = ui.addButton(root, button, Layer::Inner, {10, 10, 80, 30});
    assert(placed);
    auto expect = [&](std::optional<HSVFilter> filter, ResourceId resource) {
      ui.buildRenderCommands();
      bool found = false;
      for (const auto &command : ui.commands()) {
        if (command.type == CommandType::DrawText) {
          assert(!command.hsv); // Filtering the skin must not recolor the caption.
          continue;
        }
        if (command.type != CommandType::DrawSprite &&
            command.type != CommandType::DrawNineSlice) continue;
        found = true;
        assert((type == BackgroundType::Texture ? command.resource
                                                : command.nineSlice.resource) == resource);
        assert(command.hsv.has_value() == filter.has_value());
        if (filter) {
          assert(near(command.hsv->hueShift, filter->hueShift));
          assert(near(command.hsv->saturation, filter->saturation));
          assert(near(command.hsv->brightness, filter->brightness));
        }
      }
      assert(found);
    };
    expect({}, base);
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = SDLK_TAB;
    ui.processEvent(event);
    expect(style.focusedHSV, base);
    event = {};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.x = event.motion.y = 20;
    ui.processEvent(event);
    expect(style.hoverHSV, base);
    event = {};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = event.button.y = 20;
    ui.processEvent(event);
    expect(style.pressedHSV, base);
    assert(ui.setButtonEnabled(button, false));
    expect(style.disabledHSV, base);
    assert(ui.setButtonEnabled(button, true));
    assert(ui.setEnabled(placed.value, false));
    expect(style.disabledHSV, base);
    assert(ui.setEnabled(placed.value, true));
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    ui.processEvent(event);
    style.hoverHSV.reset();
    assert(ui.setStyle(sid, style));
    event = {};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.x = event.motion.y = 20;
    ui.processEvent(event);
    expect({}, alternate); // Sprite-name state variants remain supported.
    style.hoverResource = {};
    assert(ui.setStyle(sid, style));
    expect({}, base); // Missing state overrides leave the base sprite intact.
  }
}
static void imageElementTests() {
  UIContext ui;
  auto root = ui.rootContainer(ui.createView("image"));
  ui.setViewport(400, 300);
  auto resource = ui.createResource(1, {2, 3, 10, 20});
  assert(!ui.createImage({}).valid());
  auto image = ui.createImage(resource);
  assert(image.valid());
  auto placed =
      ui.addImage(root, image, Layer::Inner,
                  {0, 0, 40, 60, Alignment::Center, Alignment::Center});
  assert(placed);
  assert(!ui.addImage(root, image, Layer::Inner, {0, 0, 40, 60}));
  ui.buildRenderCommands();
  const auto *element = ui.element(placed.value);
  assert(element && element->component.type == ComponentType::Image);
  assert(near(element->rect.x, 180) && near(element->rect.y, 120));
  bool rendered = false;
  for (const auto &command : ui.commands())
    rendered |= command.type == CommandType::DrawSprite &&
                command.resource == resource && near(command.rect.x, 180) &&
                near(command.rect.y, 120);
  assert(rendered);
  assert(!ui.hitTest(200, 150).valid());
  ui.setViewport(600, 500);
  ui.update();
  assert(near(ui.element(placed.value)->rect.x, 280) &&
         near(ui.element(placed.value)->rect.y, 220));
  assert(ui.remove(placed.value));
  assert(!ui.image(image));
}
static void checkboxTests() {
  UIContext ui;
  auto view = ui.createView("checkbox");
  auto root = ui.rootContainer(view);
  ui.setViewport(200, 200);
  auto checkbox = ui.createCheckbox(false, 42);
  auto placed = ui.addCheckbox(root, checkbox, Layer::Inner, {10, 10, 40, 40});
  assert(placed && ui.changeView(view));
  Style style;
  style.backgroundType = BackgroundType::SolidColor;
  style.checkboxMarkColor = Color(1, 0, 0, 1);
  assert(ui.setCheckboxStyle(checkbox, ui.createStyle(style)));
  ui.buildRenderCommands();
  auto markCount = [&] {
    size_t count = 0;
    for (const auto &command : ui.commands())
      if (command.type == CommandType::DrawRect && near(command.rect.x, 20) &&
          near(command.rect.y, 20) && near(command.rect.w, 20) &&
          near(command.color.red(), 1)) ++count;
    return count;
  };
  assert(markCount() == 0);
  SDL_Event down{};
  down.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  down.button.button = SDL_BUTTON_LEFT;
  down.button.x = down.button.y = 20;
  SDL_Event up = down;
  up.type = SDL_EVENT_MOUSE_BUTTON_UP;
  ui.processEvent(down);
  auto outside = up;
  outside.button.x = 100;
  ui.processEvent(outside);
  assert(!ui.checkbox(checkbox)->checked);
  ui.drainEvents();
  ui.processEvent(down);
  ui.processEvent(up);
  assert(ui.checkbox(checkbox)->checked);
  auto events = ui.drainEvents();
  assert(std::count_if(events.begin(), events.end(), [](const auto &event) {
    return event.type == UIEventType::ValueChanged && event.actionId == 42 &&
           event.source.type == ComponentType::Checkbox;
  }) == 1);
  ui.buildRenderCommands();
  assert(markCount() == 1);
  SDL_Event key{};
  key.type = SDL_EVENT_KEY_DOWN;
  key.key.key = SDLK_SPACE;
  ui.processEvent(key);
  assert(!ui.checkbox(checkbox)->checked);
  ui.drainEvents();
  assert(ui.setCheckboxChecked(checkbox, true));
  assert(ui.drainEvents().empty());
  auto mark = ui.createResource(2, {});
  style.backgroundType = BackgroundType::Texture;
  style.resource = ui.createResource(1, {});
  style.checkboxMarkResource = mark;
  assert(ui.setCheckboxStyle(checkbox, ui.createStyle(style)));
  ui.buildRenderCommands();
  bool found = false;
  for (const auto &command : ui.commands())
    found |= command.type == CommandType::DrawSprite && command.resource == mark &&
             near(command.rect.w, 20);
  assert(found);
  style.backgroundType = BackgroundType::NineSlice;
  style.nineSlice.resource = style.resource;
  assert(ui.setCheckboxStyle(checkbox, ui.createStyle(style)));
  ui.buildRenderCommands();
  bool background = false;
  found = false;
  for (const auto &command : ui.commands()) {
    background |= command.type == CommandType::DrawNineSlice &&
                  command.nineSlice.resource == style.resource;
    found |= command.type == CommandType::DrawSprite && command.resource == mark;
  }
  assert(background && found);
  assert(ui.setCheckboxEnabled(checkbox, false));
  ui.drainEvents();
  ui.processEvent(down);
  ui.processEvent(up);
  ui.processEvent(key);
  assert(ui.checkbox(checkbox)->checked && ui.drainEvents().empty());
  assert(ui.remove(placed.value));
  assert(!ui.checkbox(checkbox) && !ui.setCheckboxChecked(checkbox, false));
}
static void hintTests() {
  UIContext ui;
  ui.setViewport(300, 200);
  auto view = ui.createView("hints");
  auto root = ui.rootContainer(view);
  auto button = ui.createButton("Button", 9);
  assert(ui.addHint(button, "First hint"));
  auto placed = ui.addButton(root, button, Layer::Inner, {10, 10, 100, 40});
  assert(placed);
  auto label = ui.createLabel("Label");
  assert(ui.addHint(label, "Label hint"));
  auto labelPlaced = ui.addLabel(root, label, Layer::Inner, {140, 10, 100, 40});
  assert(labelPlaced);
  auto hint = [&]() -> const Command * {
    ui.buildRenderCommands();
    for (const auto &command : ui.commands())
      if (command.type == CommandType::DrawHint) return &command;
    return nullptr;
  };
  assert(!hint());
  SDL_Event motion{};
  motion.type = SDL_EVENT_MOUSE_MOTION;
  motion.motion.x = 20;
  motion.motion.y = 20;
  ui.processEvent(motion);
  assert(!hint());
  ui.update(HintDelaySeconds + HintFadeSeconds);
  assert(hint() && hint()->text == "First hint" && near(hint()->rect.x, 20));
  motion.motion.x = 30;
  ui.processEvent(motion);
  assert(hint() && near(hint()->rect.x, 30));
  assert(ui.addHint(button, "Updated hint"));
  assert(!hint());
  ui.update(HintDelaySeconds + HintFadeSeconds);
  assert(hint() && hint()->text == "Updated hint");
  motion.motion.x = 150;
  ui.processEvent(motion);
  assert(!hint());
  ui.update(HintDelaySeconds + HintFadeSeconds);
  assert(hint() && hint()->text == "Label hint");
  assert(!ui.hitTest(150, 20).valid());
  assert(ui.addHint(labelPlaced.value, ""));
  assert(!hint());
  motion.motion.x = 20;
  ui.processEvent(motion);
  ui.update(HintDelaySeconds + HintFadeSeconds);
  assert(hint());
  assert(ui.setVisible(placed.value, false));
  assert(!hint());
  assert(ui.setVisible(placed.value, true));
  assert(!hint());
  ui.update(HintDelaySeconds + HintFadeSeconds);
  assert(hint());
  SDL_Event leave{};
  leave.type = SDL_EVENT_WINDOW_MOUSE_LEAVE;
  ui.processEvent(leave);
  assert(!hint());
  ui.processEvent(motion);
  auto other = ui.createView("other");
  assert(ui.changeView(other) && !hint());
  assert(ui.changeView(view) && !hint());
  ui.processEvent(motion);
  ui.update(HintDelaySeconds + HintFadeSeconds);
  assert(hint());
  assert(ui.remove(placed.value));
  assert(!ui.addHint(button, "stale") && !hint());
}
static void hintAnimationTests() {
  UIContext ui;
  auto view = ui.createView("hint animation");
  auto root = ui.rootContainer(view);
  auto button = ui.createButton("Button");
  auto placed = ui.addButton(root, button, Layer::Inner, {10, 10, 100, 40});
  assert(placed && ui.addHint(button, "First"));
  auto other = ui.createButton("Other");
  assert(ui.addButton(root, other, Layer::Inner, {120, 10, 100, 40}));
  assert(ui.addHint(other, "Second"));
  auto opacity = [&]() {
    ui.buildRenderCommands();
    for (const auto &command : ui.commands())
      if (command.type == CommandType::DrawHint)
        return command.color.alpha();
    return 0.f;
  };
  SDL_Event motion{};
  motion.type = SDL_EVENT_MOUSE_MOTION;
  motion.motion.x = motion.motion.y = 20;
  ui.processEvent(motion);
  assert(near(opacity(), 0));
  const auto layouts = ui.layoutPasses();
  ui.update(HintDelaySeconds / 2);
  assert(near(opacity(), 0));
  ui.update(HintDelaySeconds / 2);
  assert(near(opacity(), 0));
  ui.update(HintFadeSeconds / 4);
  assert(near(opacity(), .25f));
  motion.motion.x = 30; // Motion within the owner preserves the fade.
  ui.processEvent(motion);
  assert(near(opacity(), .25f));
  ui.update(HintFadeSeconds / 4);
  assert(near(opacity(), .5f));
  assert(ui.layoutPasses() == layouts); // Animation never dirties layout.
  ui.update(-1);
  ui.update(std::numeric_limits<float>::quiet_NaN());
  ui.update(std::numeric_limits<float>::infinity());
  assert(near(opacity(), .5f));
  ui.update(HintFadeSeconds);
  assert(near(opacity(), 1));
  assert(ui.addHint(button, "First")); // An unchanged hint keeps its timer.
  assert(near(opacity(), 1));
  motion.motion.x = 130;
  ui.processEvent(motion);
  assert(near(opacity(), 0));
  ui.update(HintDelaySeconds / 2);
  assert(near(opacity(), 0));
  motion.motion.x = 20;
  ui.processEvent(motion);
  ui.update(HintDelaySeconds / 2);
  assert(near(opacity(), 0)); // Returning to the first owner starts fresh.
  ui.update(HintDelaySeconds);
  assert(near(opacity(), 1));
  assert(ui.setEnabled(placed.value, false));
  assert(near(opacity(), 0));
  assert(ui.setEnabled(placed.value, true));
  assert(near(opacity(), 0));
  ui.update(HintDelaySeconds + HintFadeSeconds);
  assert(near(opacity(), 1));
  SDL_Event click{};
  click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  click.button.button = SDL_BUTTON_LEFT;
  click.button.x = click.button.y = 20;
  ui.processEvent(click);
  ui.update(1);
  assert(near(opacity(), 0));
  click.type = SDL_EVENT_MOUSE_BUTTON_UP;
  ui.processEvent(click);
  assert(near(opacity(), 0));
  ui.update(HintDelaySeconds + HintFadeSeconds);
  assert(near(opacity(), 1));
  SDL_Event lost{};
  lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
  ui.processEvent(lost);
  assert(near(opacity(), 0));
  ui.processEvent(motion);
  assert(near(opacity(), 0));
  ui.update(HintDelaySeconds + HintFadeSeconds);
  assert(near(opacity(), 1));
}
static void dynamicResourceTests() {
  UIContext ui;
  auto resource = ui.createResource(INVALID_TEXTURE_ID, {0, 0, 1, 1});
  auto image = ui.createImage(resource);
  assert(ui.setResource(resource, 12, {0, 0, 300, 400}));
  assert(ui.resource(resource)->texture == 12);
  assert(near(ui.resource(resource)->source.h, 400));
  assert(ui.setResource(resource, 13, {0, 0, 400, 300}));
  assert(ui.image(image)->resource == resource);
  assert(ui.resource(resource)->texture == 13);
  assert(near(ui.resource(resource)->source.w, 400));
  assert(!ui.setResource({}, 14, {0, 0, 1, 1}));
  assert(!ui.setResource(resource, INVALID_TEXTURE_ID, {0, 0, 1, 1}));
  assert(!ui.setResource(resource, 14, {0, 0, 0, 1}));
  assert(!ui.setResource(resource, 14, {0, 0, NAN, 1}));
  assert(ui.resource(resource)->texture == 13);
}
static void contextMenuTests() {
  UIContext ui;
  ui.setViewport(300, 200);
  const auto view = ui.createView("Context menus");
  const auto parent = ui.createContainer(200, 160);
  assert(
      ui.addInnerContainer(ui.rootContainer(view), parent, {0, 0, 200, 160}));
  const auto button = ui.createButton("Under menu", 10);
  const auto placed =
      ui.addButton(parent, button, Layer::Inner, {0, 0, 200, 160});
  assert(placed);
  const auto source = componentRef(ComponentType::Button, button);
  const std::vector<ContextMenuItem> items{
      {"Unavailable", 11, false}, {"Open", 12}, {"Kick", 13}};
  auto open = [&] {
    return ui.openContextMenu(290, 195, items, source, 42, {.width = 180});
  };
  auto mouse = [&](Uint32 type, float x, float y,
                   Uint8 which = SDL_BUTTON_LEFT) {
    SDL_Event event{};
    event.type = type;
    event.button.button = which;
    event.button.x = x;
    event.button.y = y;
    const bool wasOpen = ui.contextMenuOpen();
    const bool consumed = ui.processEvent(event);
    assert(!wasOpen || consumed);
  };
  auto key = [&](SDL_Keycode code) {
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = code;
    assert(ui.processEvent(event));
  };
  assert(!ui.openContextMenu(NAN, 0, items));
  assert(!ui.openContextMenu(0, 0, {}));
  assert(!ui.openContextMenu(0, 0, items, {}, 0, {.rowHeight = 0}));
  const auto detached = ui.createContainer(100, 100);
  const auto detachedButton = ui.createButton("Detached");
  assert(ui.addButton(detached, detachedButton, Layer::Inner, {0, 0, 100, 32}));
  assert(!ui.openContextMenu(
      0, 0, items, componentRef(ComponentType::Button, detachedButton)));
  assert(open());
  auto rect = ui.contextMenuRect();
  assert(near(rect.x, 120) && near(rect.y, 104));
  ui.buildRenderCommands();
  assert(std::any_of(ui.commands().begin(), ui.commands().end(), [](const auto &c) { return c.text == "Kick"; }));
  assert(ui.commands().back().type == CommandType::PopClip);
  assert(!ui.resizeCursorAt(120, 104));
  // The right-button release that opened the menu never selects an item.
  mouse(SDL_EVENT_MOUSE_BUTTON_UP, rect.x + 10, rect.y + 10, SDL_BUTTON_RIGHT);
  mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, rect.x + 10, rect.y + 10);
  mouse(SDL_EVENT_MOUSE_BUTTON_UP, rect.x + 10, rect.y + 10);
  assert(ui.contextMenuOpen() && ui.drainEvents().empty());
  mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, rect.x + 10, rect.y + 40);
  mouse(SDL_EVENT_MOUSE_BUTTON_UP, rect.x + 10, rect.y + 40);
  auto events = ui.drainEvents();
  assert(events.size() == 1 &&
         events[0].type == UIEventType::ContextMenuSelected);
  assert(events[0].actionId == 12 && events[0].contextId == 42 &&
         events[0].source == source);
  assert(!ui.contextMenuOpen());
  assert(open());
  key(SDLK_DOWN); // Skips the disabled first entry.
  key(SDLK_RETURN);
  events = ui.drainEvents();
  assert(events.size() == 1 && events[0].actionId == 12);
  assert(open());
  key(SDLK_UP);
  key(SDLK_RETURN);
  events = ui.drainEvents();
  assert(events.size() == 1 && events[0].actionId == 13);
  assert(open());
  // Dismissal cannot activate the underlying button.
  mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 10, 10);
  mouse(SDL_EVENT_MOUSE_BUTTON_UP, 10, 10);
  events = ui.drainEvents();
  assert(std::none_of(events.begin(), events.end(), [](const auto &e) {
    return e.type == UIEventType::Click;
  }));
  assert(open());
  key(SDLK_ESCAPE);
  assert(!ui.contextMenuOpen());
  assert(open());
  ui.setVisible(ui.container(parent)->placement, false);
  assert(!ui.contextMenuOpen() && !open());
  ui.setVisible(ui.container(parent)->placement, true);
  assert(open());
  ui.setEnabled(ui.container(parent)->placement, false);
  assert(!ui.contextMenuOpen());
  ui.setEnabled(ui.container(parent)->placement, true);
  assert(open());
  ui.setButtonEnabled(button, false);
  assert(!ui.contextMenuOpen() && !open());
  ui.setButtonEnabled(button, true);
  assert(open());
  auto hiddenPlacement = ui.element(placed.value)->placement;
  hiddenPlacement.visible = false;
  ui.setPlacement(placed.value, hiddenPlacement);
  ui.update();
  assert(!ui.contextMenuOpen());
  hiddenPlacement.visible = true;
  ui.setPlacement(placed.value, hiddenPlacement);
  assert(open());
  auto other = ui.createView("Other");
  ui.changeView(other);
  assert(!ui.contextMenuOpen() && !open());
  ui.changeView(view);
  assert(open());
  SDL_Event lost{};
  lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
  ui.processEvent(lost);
  assert(!ui.contextMenuOpen());
  assert(open());
  ui.remove(placed.value);
  assert(!ui.contextMenuOpen() && !open());
  // Background menus have no owner and scroll when taller than the viewport.
  ui.setViewport(100, 64);
  assert(ui.openContextMenu(90, 60, items));
  rect = ui.contextMenuRect();
  assert(near(rect.x, 0) && near(rect.y, 0) && near(rect.w, 100) &&
         near(rect.h, 64));
  SDL_Event wheel{};
  wheel.type = SDL_EVENT_MOUSE_WHEEL;
  wheel.wheel.y = -1;
  assert(ui.processEvent(wheel));
  mouse(SDL_EVENT_MOUSE_BUTTON_DOWN, 10, 40);
  mouse(SDL_EVENT_MOUSE_BUTTON_UP, 10, 40);
  events = ui.drainEvents();
  assert(events.size() == 1 && events[0].actionId == 13);
  assert(ui.openContextMenu(0, 0, items));
  key(SDLK_END);
  key(SDLK_RETURN);
  events = ui.drainEvents();
  assert(events.size() == 1 && events[0].actionId == 13);
  assert(ui.openContextMenu(0, 0, items));
  ui.setViewport(20, 10);
  ui.update();
  assert(!ui.contextMenuOpen());
}
static void contextSubmenuTests() {
  UIContext ui;
  ui.setViewport(640, 240);
  const auto view = ui.createView("Submenus");
  const auto owner = ui.createButton("Owner");
  assert(ui.addButton(ui.rootContainer(view), owner, Layer::Inner,
                      {0, 0, 40, 30}));
  const auto source = componentRef(ComponentType::Button, owner);
  const auto icon = ui.createResource(1, {0, 0, 20, 20});
  std::vector<ContextMenuItem> items{{"Assign",
                                      0,
                                      true,
                                      {{"Alice", 11, true, {}, 0, icon},
                                       {"Unavailable", 12, false},
                                       {"Bob", 13, true, {}, 99}}},
                                     {"Remove", 14}};
  auto open = [&](float x = 20) {
    assert(ui.openContextMenu(x, 20, items, source, 42, {.width = 160}));
  };
  auto hover = [&](float x, float y) {
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.x = x;
    e.motion.y = y;
    assert(ui.processEvent(e));
  };
  auto click = [&](float x, float y) {
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.button = SDL_BUTTON_LEFT;
    e.button.x = x;
    e.button.y = y;
    assert(ui.processEvent(e));
    e.type = SDL_EVENT_MOUSE_BUTTON_UP;
    assert(ui.processEvent(e));
  };
  auto key = [&](SDL_Keycode k) {
    SDL_Event e{};
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.key = k;
    assert(ui.processEvent(e));
  };
  open();
  hover(30, 30);
  assert(ui.contextMenuDepth() == 2);
  auto sub = ui.contextMenuRect(1);
  assert(near(sub.x, 180) && near(sub.y, 20));
  hover(sub.x + 10, sub.y + 40);
  click(sub.x + 10, sub.y + 40);
  assert(ui.contextMenuOpen() && ui.drainEvents().empty());
  hover(sub.x + 10, sub.y + 10);
  ui.buildRenderCommands();
  assert(std::any_of(ui.commands().begin(), ui.commands().end(),
                     [&](const auto &c) { return c.resource == icon; }));
  click(sub.x + 10, sub.y + 10);
  auto events = ui.drainEvents();
  assert(events.size() == 1 && events[0].actionId == 11 &&
         events[0].contextId == 0 && events[0].source == source);
  assert(!ui.contextMenuOpen());
  open();
  hover(30, 30);
  hover(30, 60);
  assert(ui.contextMenuDepth() == 1);
  open(630);
  const auto root = ui.contextMenuRect();
  hover(root.x + 10, root.y + 10);
  sub = ui.contextMenuRect(1);
  assert(near(sub.x + sub.w, root.x));
  key(SDLK_LEFT);
  assert(ui.contextMenuDepth() == 1);
  key(SDLK_RIGHT);
  assert(ui.contextMenuDepth() == 2);
  key(SDLK_DOWN);
  key(SDLK_RETURN);
  events = ui.drainEvents();
  assert(events.size() == 1 && events[0].actionId == 13 &&
         events[0].contextId == 99);
  open();
  key(SDLK_DOWN);
  key(SDLK_RIGHT);
  key(SDLK_ESCAPE);
  assert(ui.contextMenuDepth() == 1);
  key(SDLK_ESCAPE);
  assert(!ui.contextMenuOpen());
  open();
  hover(30, 30);
  ui.setButtonEnabled(owner, false);
  assert(!ui.contextMenuOpen());
  ui.setButtonEnabled(owner, true);
  open(); hover(30, 30);
  ui.setViewport(620, 200); ui.update();
  assert(ui.contextMenuDepth() == 1);
  ui.setViewport(640, 240);
  items = {{"Root", 0, true, {{"Nested", 0, true, {{"Leaf", 17, true, {}, 123}}}}}};
  open(); hover(30, 30);
  sub = ui.contextMenuRect(1); hover(sub.x + 10, sub.y + 10);
  assert(ui.contextMenuDepth() == 3);
  key(SDLK_RETURN); events = ui.drainEvents();
  // Hovering the parent opens the third level; its leaf still needs selection.
  assert(events.empty());
  key(SDLK_DOWN); key(SDLK_RETURN); events = ui.drainEvents();
  assert(events.size() == 1 && events[0].actionId == 17 && events[0].contextId == 123);
  open();
  std::vector<ContextMenuItem> oversized(4097);
  assert(!ui.openContextMenu(0, 0, std::move(oversized)) && ui.contextMenuOpen());
  std::vector<ContextMenuItem> many;
  for (uint64_t i = 0; i < 20; ++i)
    many.push_back({std::to_string(i), 15, true, {}, i});
  items = {{"Many", 0, true, many}};
  ui.setViewport(640, 64);
  open();
  const auto parent = ui.contextMenuRect();
  hover(parent.x + 10, parent.y + 10);
  sub = ui.contextMenuRect(1);
  hover(sub.x + 10, sub.y + 10);
  SDL_Event wheel{};
  wheel.type = SDL_EVENT_MOUSE_WHEEL;
  wheel.wheel.y = -1;
  assert(ui.processEvent(wheel));
  click(sub.x + 10, sub.y + 40);
  events = ui.drainEvents();
  assert(events.size() == 1 && events[0].contextId == 2);
}
static void labelFontAtlasTests() {
  UIContext ui;
  const auto view = ui.createView("Font atlases");
  const auto label = ui.createLabel("Chat message");
  const auto other = ui.createLabel("Normal label");
  assert(ui.addLabel(ui.rootContainer(view), label, Layer::Inner, {10, 10, 200, 40}));
  assert(ui.addLabel(ui.rootContainer(view), other, Layer::Inner, {10, 60, 200, 40}));
  assert(!ui.setLabelFontAtlas({}, 7));
  assert(!ui.setLabelFontAtlas(label, -2));
  ui.update();
  const auto passes = ui.layoutPasses();
  assert(ui.setLabelFontAtlas(label, 7));
  ui.setLabelText(label, "Updated chat message");
  assert(ui.setLabelStyle(label, ui.createStyle()));
  ui.buildRenderCommands();
  assert(ui.layoutPasses() == passes);
  bool found = false;
  for (const auto &command : ui.commands()) {
    if (command.text == "Updated chat message") {
      assert(command.type == CommandType::DrawText && command.fontAtlas == 7);
      assert(near(command.rect.w, 200));
      found = true;
    } else if (command.text == "Normal label") {
      assert(command.fontAtlas == INVALID_FONT_ATLAS);
    }
  }
  assert(found);
  assert(ui.setLabelFontAtlas(label, INVALID_FONT_ATLAS));
  assert(ui.label(label)->fontAtlas == INVALID_FONT_ATLAS);
}
int main() {
  labelFontAtlasTests();
  contextMenuTests();
  contextSubmenuTests();
  dynamicResourceTests();
  rendererIntegrationTest();
  hintTests();
  hintAnimationTests();
  checkboxTests();
  jsonLoadingTests();
  poolTests();
  hierarchyAndLayout();
  alignmentAndResizeTests();
  followParentResizeTests();
  scrollAndCommands();
  scrollbarCommands();
  wheelAndClipTests();
  interactionResizeTests();
  centeredWindowResizeTests();
  resizeCursorTests();
  systemCursorIntegrationTest();
  dragTests();
  inputTests();
  textboxTests();
  pointerTextSelectionTest();
  fittedInputTests();
  comboIndicatorTests();
  comboSpriteIndicatorSizingTests();
  comboPopupSkinTests();
  comboPopupTests();
  buttonIconTests();
  disabledButtonTests();
  buttonHSVStateTests();
  imageElementTests();
  demoJsonLoadingTest();
  hsvJsonLoadingTests();
  jsonRoundTripTest();
  std::cout << "DuskUI core tests passed\n";
}
