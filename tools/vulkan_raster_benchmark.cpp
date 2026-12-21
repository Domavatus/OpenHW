// Synthetic Vulkan raster benchmark: no game data, no ray tracing, no desktop input.
// Through the production recorder and Vulkan replay it draws two-pixel GL_POINTS on
// a 64x64 grid (checked pixel by pixel), texture upload bursts and fleets of textured hulls issued like
// Mesh.c's immediate fallback, then times CPU preparation and recording.
#include "../src/Modern/LegacyD3D12GL.cpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <chrono>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
#if !defined(_WIN32)
#include <SDL.h>
#endif

namespace {
using Clock = std::chrono::steady_clock;
constexpr unsigned kSize = 128, kGrid = 64;
constexpr unsigned kCounts[] = {128, 512, 2048, 4096};
constexpr unsigned kRuns = 3, kWarmup = 5, kMeasured = 25;

// group 0: one draw for all; batch: one call per point with HW_BATCH_POINTS behavior
struct Variant { const char *name; unsigned group; bool batch; };
constexpr Variant kVariants[] = {{"separate", 1, false}, {"group32", 32, false}, {"single", 0, false}, {"batched", 1, true}};

struct Sample { double geometry, prepare, record, frame; unsigned draws, redundantPipelines; };

void require(bool condition, const std::string &message)
{
    if (!condition) throw std::runtime_error(message);
}

double milliseconds(Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

// Distinct, deterministic, never black.
std::array<unsigned char, 3> colorOf(unsigned i)
{
    return {static_cast<unsigned char>(32 + (i * 37) % 224), static_cast<unsigned char>(32 + (i * 101) % 224),
            static_cast<unsigned char>(32 + (i * 13 + i / 64) % 224)};
}

// Point i sits on the corner shared by the four pixels of grid cell i (row-major).
float cellCenter(unsigned cell) { return float(2 * cell + 1) / float(kGrid) - 1.0f; }

void beginScene()
{
    hwglViewport(0, 0, kSize, kSize);
    hwglClearColor(0, 0, 0, 1);
    hwglClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    hwglMatrixMode(GL_PROJECTION); hwglLoadIdentity();
    hwglMatrixMode(GL_MODELVIEW); hwglLoadIdentity();
    for (GLenum cap : {GL_LIGHTING, GL_TEXTURE_2D, GL_BLEND, GL_CULL_FACE, GL_DEPTH_TEST}) hwglDisable(cap);
}

void recordPoints(unsigned count, unsigned group)
{
    beginScene();
    hwglPointSize(2.0f);
    const unsigned step = group ? group : count;
    for (unsigned first = 0; first < count; first += step)
    {
        hwglBegin(GL_POINTS);
        for (unsigned i = first; i < std::min(count, first + step); ++i)
        {
            const auto c = colorOf(i);
            hwglColor4ub(c[0], c[1], c[2], 255);
            hwglVertex2f(cellCenter(i % kGrid), cellCenter(i / kGrid));
        }
        hwglEnd();
    }
    hwglPointSize(1.0f);
}

unsigned drawCommands()
{
    return unsigned(std::count_if(gCommands.begin(), gCommands.end(),
                                  [](const RasterCommand &c) { return c.type == RasterCommand::Draw; }));
}

Sample frame(unsigned count, const Variant &variant)
{
    gBatchPoints = variant.batch;
    const auto start = Clock::now();
    hwvulkan::beginFrame(kSize, kSize);
    require(hwvulkan::frameOpen(), "open Vulkan frame");
    const auto geometryStart = Clock::now();
    recordPoints(count, variant.group);
    const auto geometryEnd = Clock::now();
    const unsigned draws = drawCommands();
    require(hwvulkan::present(), std::string("present: ") + hwvulkan::lastError());
    const auto timings = hwvulkan::lastFrameStats();
    return {milliseconds(geometryEnd - geometryStart), timings.prepareMs, timings.recordMs,
            milliseconds(Clock::now() - start), draws, timings.redundantPipelineBinds};
}

// One GL call per point, as the game issues them, with every case that must
// end a batch: size and blend changes, an intervening transparent quad, plus
// overlapping and partly clipped points.
void recordMixedPoints(unsigned count)
{
    beginScene();
    for (unsigned i = 0; i < count; ++i)
    {
        if (i % 50 == 25)
        {
            hwglEnable(GL_BLEND); hwglBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            hwglColor4ub(255, 255, 255, 96);
            hwglBegin(GL_QUADS);
            hwglVertex2f(-.5f, -.5f); hwglVertex2f(.5f, -.5f); hwglVertex2f(.5f, .5f); hwglVertex2f(-.5f, .5f);
            hwglEnd();
            hwglDisable(GL_BLEND);
        }
        const bool additive = i % 40 >= 20 && i % 40 < 25;
        if (i % 60 == 30) { hwglMatrixMode(GL_MODELVIEW); hwglLoadIdentity(); hwglTranslatef(i % 120 ? 0.f : 1.f / kGrid, 0, 0); }
        if (additive) { hwglEnable(GL_BLEND); hwglBlendFunc(GL_ONE, GL_ONE); }
        hwglPointSize(float(1 + (i / 7) % 3));
        const unsigned cell = i % 9 == 0 && i ? i - 1 : i;  // overlap the previous point
        const float x = i % 13 == 0 ? 1.0f : cellCenter(cell % kGrid);  // half outside the image
        const auto c = colorOf(i);
        hwglColor4ub(c[0], c[1], c[2], 255);
        hwglBegin(GL_POINTS); hwglVertex2f(x, cellCenter(cell / kGrid % kGrid)); hwglEnd();
        if (additive) hwglDisable(GL_BLEND);
    }
    hwglPointSize(1.0f);
}

// Renders one frame and returns its RGBA pixels, rows from the top.
std::vector<unsigned char> capture(const std::function<void()> &record, bool batch, unsigned &draws,
                                   unsigned width = kSize, unsigned height = kSize)
{
    gBatchPoints = batch;
    hwvulkan::testReadback = true;
    hwvulkan::beginFrame(width, height);
    require(hwvulkan::frameOpen(), "open Vulkan frame");
    record();
    draws = drawCommands();
    auto &slot = hwvulkan::frames[hwvulkan::frameIndex];
    require(hwvulkan::present(), std::string("present: ") + hwvulkan::lastError());
    hwvulkan::testReadback = false;
    gBatchPoints = false;
    const auto *data = static_cast<const unsigned char *>(slot.readback.mapped);
    const bool bgra = hwvulkan::format == VK_FORMAT_B8G8R8A8_UNORM;
    std::vector<unsigned char> rgba(size_t(width) * height * 4);
    for (size_t p = 0; p < size_t(width) * height; ++p)
    {
        rgba[p * 4] = data[p * 4 + (bgra ? 2 : 0)];
        rgba[p * 4 + 1] = data[p * 4 + 1];
        rgba[p * 4 + 2] = data[p * 4 + (bgra ? 0 : 2)];
        rgba[p * 4 + 3] = data[p * 4 + 3];
    }
    return rgba;
}

// Batching must not change a single byte, and must reduce draws when it can.
void verifyBatching()
{
    unsigned draws = 0;
    for (bool mark : {false, true})
    {
        capture([mark] {
            beginScene();
            hwglPointSize(2.0f);
            for (unsigned i = 0; i < 2; ++i)
            {
                if (i && mark) hwglMarkSnapshot(HW_LEGACY_RASTER_WORLD);
                hwglBegin(GL_POINTS); hwglVertex2f(cellCenter(i), cellCenter(0)); hwglEnd();
            }
            hwglPointSize(1.0f);
        }, true, draws);
        require(draws == (mark ? 2u : 1u), "only a snapshot mark may end this point batch");
    }
    capture([] { recordPoints(4096, 1); }, true, draws);
    require(draws == 4096 / kPointBatch, "4,096 compatible points must take 128 draws");
    for (unsigned count : {0u, 1u, 31u, 32u, 33u, 4096u})
    {
        const auto mixed = [count] { recordMixedPoints(count); };
        unsigned plainDraws = 0, batchedDraws = 0;
        const auto plain = capture(mixed, false, plainDraws), batched = capture(mixed, true, batchedDraws);
        require(plain == batched, "batched mixed points differ for " + std::to_string(count) + " points");
        require(count < 2 || batchedDraws < plainDraws, "batching must merge compatible points");
        require(count == 0 || std::any_of(plain.begin(), plain.end(), [](unsigned char v) { return v && v != 255; }),
                "mixed points must be visible");
        if (count == 4096) require(batchedDraws > 4096 / kPointBatch, "mixed state must split batches");
        std::printf("# mixed %u points: %u draws plain, %u batched, images identical\n", count, plainDraws, batchedDraws);
    }
}

// Expected image, rows from the top as the readback stores them.
std::vector<unsigned char> reference(unsigned count)
{
    std::vector<unsigned char> image(kSize * kSize * 4, 0);
    for (size_t p = 3; p < image.size(); p += 4) image[p] = 255;
    for (unsigned i = 0; i < count; ++i)
    {
        const unsigned x = 2 * (i % kGrid), y = kSize - 2 - 2 * (i / kGrid);
        for (unsigned dy = 0; dy < 2; ++dy)
            for (unsigned dx = 0; dx < 2; ++dx)
            {
                const auto c = colorOf(i);
                std::copy(c.begin(), c.end(), image.begin() + ((y + dy) * kSize + x + dx) * 4);
            }
    }
    return image;
}

void verify(unsigned count, const Variant &variant)
{
    unsigned draws = 0;
    const auto image = capture([&] { recordPoints(count, variant.group); }, variant.batch, draws);
    if (variant.batch) require(draws == (count + 31) / 32, "batched points must use one draw per 32 points");
    const auto expected = reference(count);
    unsigned lit = 0;
    for (unsigned p = 0; p < kSize * kSize; ++p)
    {
        require(std::equal(&image[p * 4], &image[p * 4] + 4, &expected[p * 4]),
                std::string(variant.name) + " pixel mismatch at " + std::to_string(p % kSize) + "," +
                    std::to_string(p / kSize) + " for " + std::to_string(count) + " points");
        lit += image[p * 4] || image[p * 4 + 1] || image[p * 4 + 2];
    }
    require(lit == count * 4, "each point must cover exactly four pixels");
}

// --- Fleets: repeated hulls, four materials per hull, a distinct transform per ship.
constexpr unsigned kFleetWidth = 640, kFleetHeight = 360, kHullRuns = 4, kRunTriangles = 60;
constexpr unsigned kFleets[] = {20, 200};
struct HullTriangle { float position[3][3], uv[3][2]; };
std::vector<HullTriangle> gHull;
GLuint gMaterials[4];
// The same hull as Mesh.c registers it: a vertex per corner, face normals and a
// material per polygon, read through HWPersistentMeshSource offsets.
struct HullVertex { float position[3]; int32_t normal; };
struct HullPolygon { uint16_t index[3], material; float uv[3][2]; int32_t faceNormal; };
std::vector<HullVertex> gHullVertices;
std::vector<HullPolygon> gHullPolygons;
const float gHullNormal[3] = {0, 0, 1}; // GL's default current normal, as immediate ships get

HWPersistentMeshSource hullSource()
{
    HWPersistentMeshSource s{};
    s.identity = s.polygons = gHullPolygons.data(); s.vertices = gHullVertices.data(); s.normals = gHullNormal;
    s.vertexCount = unsigned(gHullVertices.size()); s.normalCount = 1; s.polygonCount = unsigned(gHullPolygons.size());
    s.vertexStride = sizeof(HullVertex); s.normalStride = sizeof gHullNormal; s.polygonStride = sizeof(HullPolygon);
    s.normalIndexOffset = offsetof(HullVertex, normal); s.faceNormalOffset = offsetof(HullPolygon, faceNormal);
    s.materialOffset = offsetof(HullPolygon, material);
    for (unsigned c = 0; c < 3; ++c)
    {
        s.indexOffset[c] = unsigned(offsetof(HullPolygon, index) + c * sizeof(uint16_t));
        s.uvOffset[c] = unsigned(offsetof(HullPolygon, uv) + c * 2 * sizeof(float));
    }
    return s;
}

// A squashed 12x10 UV sphere: 240 triangles in four material runs, shaded on the
// CPU as Mesh.c does, with nearest-filtered checker textures for exact images.
void buildFleetAssets()
{
    constexpr unsigned rings = 12, segments = kHullRuns * kRunTriangles / (2 * rings);
    constexpr float pi = 3.14159265f;
    auto point = [](unsigned ring, unsigned segment, float *p, float *uv) {
        const float theta = pi * ring / rings, phi = 2 * pi * segment / segments;
        p[0] = 2.0f * std::sin(theta) * std::cos(phi);
        p[1] = 0.6f * std::cos(theta);
        p[2] = 0.8f * std::sin(theta) * std::sin(phi);
        uv[0] = float(segment) / segments;
        uv[1] = float(ring) / rings;
    };
    for (unsigned r = 0; r < rings; ++r)
        for (unsigned s = 0; s < segments; ++s)
            for (unsigned half = 0; half < 2; ++half)
            {
                HullTriangle t{};
                const unsigned corners[2][3][2] = {{{r, s}, {r + 1, s}, {r + 1, s + 1}}, {{r, s}, {r + 1, s + 1}, {r, s + 1}}};
                for (unsigned c = 0; c < 3; ++c) point(corners[half][c][0], corners[half][c][1], t.position[c], t.uv[c]);
                HullPolygon p{};
                for (unsigned c = 0; c < 3; ++c)
                {
                    p.index[c] = uint16_t(gHullVertices.size());
                    gHullVertices.push_back({{t.position[c][0], t.position[c][1], t.position[c][2]}, 0});
                    p.uv[c][0] = t.uv[c][0]; p.uv[c][1] = t.uv[c][1];
                }
                p.material = uint16_t(gHull.size() / kRunTriangles);
                gHullPolygons.push_back(p);
                gHull.push_back(t);
            }
    hwglGenTextures(4, gMaterials);
    for (unsigned m = 0; m < 4; ++m)
    {
        std::vector<unsigned char> texels(32 * 32 * 4);
        for (unsigned i = 0; i < 32 * 32; ++i)
        {
            const bool dark = ((i % 32) / 4 + (i / 32) / 4) % 2;
            const auto c = colorOf(m * 7 + 3);
            for (unsigned k = 0; k < 3; ++k) texels[i * 4 + k] = static_cast<unsigned char>(dark ? c[k] / 2 : c[k]);
            texels[i * 4 + 3] = 255;
        }
        hwglBindTexture(GL_TEXTURE_2D, gMaterials[m]);
        hwglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        hwglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        hwglTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 32, 32, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels.data());
    }
}

// Ships on a grid facing a camera that turns by `cameraDegrees`. Immediate ships
// send every vertex through GL calls with a CPU colour as Mesh.c's fallback does;
// resident ships record their material runs from the registered hull instead.
void recordFleet(unsigned ships, float cameraDegrees, bool resident = false)
{
    hwglViewport(0, 0, kFleetWidth, kFleetHeight);
    hwglClearColor(0, 0, 0, 1);
    hwglClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    hwglMatrixMode(GL_PROJECTION); hwglLoadIdentity();
    hwglFrustum(-1.78, 1.78, -1.0, 1.0, 1.0, 400.0);
    hwglMatrixMode(GL_MODELVIEW); hwglLoadIdentity();
    hwglTranslatef(0, 0, -40); hwglRotatef(cameraDegrees, 0, 1, 0);
    for (GLenum cap : {GL_LIGHTING, GL_BLEND}) hwglDisable(cap);
    for (GLenum cap : {GL_TEXTURE_2D, GL_DEPTH_TEST, GL_CULL_FACE}) hwglEnable(cap);
    const unsigned columns = unsigned(std::ceil(std::sqrt(ships * 16.0 / 9.0)));
    const unsigned rows = (ships + columns - 1) / columns;
    const float spacing = 64.0f / columns;
    const auto source = hullSource();
    HWLegacyShadeState shade{};
    for (float &c : shade.base) c = 1;
    shade.parameters[0] = 1;
    hwvulkan::beginScene(nullptr);
    const int previousHullDraw = hwglSetShipHullDraw(resident);
    for (unsigned i = 0; i < ships; ++i)
    {
        hwglPushMatrix();
        hwglTranslatef((i % columns + 0.5f - columns / 2.0f) * spacing, (i / columns + 0.5f - rows / 2.0f) * spacing,
                       float(i % 3) * spacing);
        hwglRotatef(float(i * 37 % 360), 0.3f, 1, 0);
        hwglScalef(spacing * 0.3f, spacing * 0.3f, spacing * 0.3f);
        HWShipHullRecording hull{};
        require(!resident || hwglBeginShipHullRecording(&source, &hull), "begin resident hull recording");
        for (unsigned run = 0; run < kHullRuns; ++run)
        {
            hwglBindTexture(GL_TEXTURE_2D, gMaterials[(i + run) % 4]);
            if (resident)
            {
                require(hwglRecordShipHullRun(&hull, run * kRunTriangles, 1, &shade) == kRunTriangles,
                        "record resident hull run");
                continue;
            }
            hwglBegin(GL_TRIANGLES);
            for (unsigned t = run * kRunTriangles; t < (run + 1) * kRunTriangles; ++t)
            {
                const auto &tri = gHull[t];
                hwglColor4ub(255, 255, 255, 255);
                for (unsigned c = 0; c < 3; ++c)
                {
                    hwglTexCoord2f(tri.uv[c][0], tri.uv[c][1]);
                    hwglVertex3f(tri.position[c][0], tri.position[c][1], tri.position[c][2]);
                }
            }
            hwglEnd();
        }
        hwglPopMatrix();
    }
    hwglSetShipHullDraw(previousHullDraw);
    hwvulkan::endScene();
    for (GLenum cap : {GL_TEXTURE_2D, GL_DEPTH_TEST, GL_CULL_FACE}) hwglDisable(cap);
}

Sample fleetFrame(unsigned ships, float cameraDegrees, bool resident)
{
    const auto start = Clock::now();
    hwvulkan::beginFrame(kFleetWidth, kFleetHeight);
    require(hwvulkan::frameOpen(), "open Vulkan frame");
    const auto geometryStart = Clock::now();
    recordFleet(ships, cameraDegrees, resident);
    const auto geometryEnd = Clock::now();
    require(hwvulkan::present(), std::string("present: ") + hwvulkan::lastError());
    const auto s = hwvulkan::lastFrameStats();
    return {milliseconds(geometryEnd - geometryStart), s.prepareMs, s.recordMs, milliseconds(Clock::now() - start),
            s.draws, s.redundantPipelineBinds};
}

// Cached and uncached replay must produce the same bytes, and ships must be visible.
// Resident hulls must cover the same pixels as immediate ones; they are mission-lit
// like D3D12 hulls, so their colours differ. Streaming them because device memory
// is refused, or re-uploading them after the mesh is forgotten, must not change a byte;
// neither may drawing repeated resident hulls as instances.
void verifyFleets()
{
    for (unsigned ships : kFleets)
    {
        unsigned draws = 0, residentDraws = 0;
        std::vector<unsigned char> images[2];
        for (bool cached : {false, true})
        {
            hwvulkan::bindingCache = cached;
            images[cached] = capture([ships] { recordFleet(ships, 15); }, false, draws, kFleetWidth, kFleetHeight);
        }
        hwvulkan::bindingCache = true;
        require(images[0] == images[1], "cached bindings change the fleet image");
        auto residentImage = [&] { return capture([ships] { recordFleet(ships, 15, true); }, false, residentDraws, kFleetWidth, kFleetHeight); };
        hwvulkan::shipInstancing = true;
        const auto resident = residentImage();
        const unsigned instanced = hwvulkan::lastFrameStats().instancedHulls;
        hwvulkan::shipInstancing = false;
        require(residentImage() == resident, "instanced hulls change the fleet image");
        require(hwvulkan::lastFrameStats().instancedHulls == 0, "instancing must be off when disabled");
        require(instanced > 0, "repeated resident hulls must be instanced");
        auto coverage = [](const std::vector<unsigned char> &image) {
            std::vector<bool> lit(image.size() / 4);
            for (size_t p = 0; p < lit.size(); ++p) lit[p] = image[p * 4] || image[p * 4 + 1] || image[p * 4 + 2];
            return lit;
        };
        require(coverage(resident) == coverage(images[0]), "resident hulls cover other pixels");
        require(residentDraws == draws && hwvulkan::residentGeometryBytes > 0, "resident hulls must be drawn from device memory");
        hwvulkan::testGeometryBudget = 1;
        hwglForgetImmutableMesh(gHullPolygons.data());
        require(residentImage() == resident, "streamed fallback changes the fleet image");
        require(hwvulkan::lastFrameStats().geometryStreamed == ships * kHullRuns, "refused runs must be streamed");
        hwvulkan::testGeometryBudget = 0;
        hwglForgetImmutableMesh(gHullPolygons.data());
        require(residentImage() == resident, "re-registered hulls change the fleet image");
        require(hwvulkan::lastFrameStats().geometryUploads == kHullRuns, "each run is uploaded once");
        require(draws == ships * kHullRuns, "every hull material run must be one draw");
        size_t lit = 0;
        for (size_t p = 0; p < images[0].size(); p += 4) lit += images[0][p] || images[0][p + 1] || images[0][p + 2];
        require(lit > size_t(kFleetWidth) * kFleetHeight / 50, "fleet must cover the image");
        std::printf("# fleet %u ships: %u draws, %zu lit pixels, %u resident hulls instanced; cached and uncached images identical, resident coverage identical, streamed, re-uploaded and non-instanced resident images identical\n", ships, draws, lit, instanced);
    }
}

// --- Uploads: every frame replaces `count` 256x256 textures and draws each once,
// as when new materials stream in. The first use of a texture uploads it.
constexpr unsigned kUploadCounts[] = {4, 36}; // square grids, so every cell is drawn
constexpr unsigned kTextureSize = 256;
std::vector<GLuint> gUploadTextures;

void recordUploads(unsigned count, unsigned frame)
{
    if (!gUploadTextures.empty()) hwglDeleteTextures(GLsizei(gUploadTextures.size()), gUploadTextures.data());
    gUploadTextures.assign(count, 0);
    hwglGenTextures(GLsizei(count), gUploadTextures.data());
    hwglViewport(0, 0, kSize, kSize);
    hwglClearColor(0, 0, 0, 1);
    hwglClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    hwglMatrixMode(GL_PROJECTION); hwglLoadIdentity(); hwglOrtho(0, 1, 0, 1, -1, 1);
    hwglMatrixMode(GL_MODELVIEW); hwglLoadIdentity();
    hwglEnable(GL_TEXTURE_2D);
    const unsigned columns = unsigned(std::ceil(std::sqrt(double(count))));
    const float cell = 1.0f / columns;
    std::vector<unsigned char> texels(kTextureSize * kTextureSize * 4);
    for (unsigned i = 0; i < count; ++i)
    {
        const auto c = colorOf(i + frame);
        for (unsigned p = 0; p < kTextureSize * kTextureSize; ++p)
        {
            const bool dark = ((p % kTextureSize) / 32 + (p / kTextureSize) / 32) % 2;
            for (unsigned k = 0; k < 3; ++k) texels[p * 4 + k] = static_cast<unsigned char>(dark ? c[k] / 2 : c[k]);
            texels[p * 4 + 3] = 255;
        }
        hwglBindTexture(GL_TEXTURE_2D, gUploadTextures[i]);
        hwglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        hwglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        hwglTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kTextureSize, kTextureSize, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels.data());
        const float x = (i % columns) * cell, y = (i / columns) * cell;
        hwglColor4ub(255, 255, 255, 255);
        hwglBegin(GL_QUADS);
        hwglTexCoord2f(0, 0); hwglVertex2f(x, y);
        hwglTexCoord2f(1, 0); hwglVertex2f(x + cell, y);
        hwglTexCoord2f(1, 1); hwglVertex2f(x + cell, y + cell);
        hwglTexCoord2f(0, 1); hwglVertex2f(x, y + cell);
        hwglEnd();
    }
    hwglDisable(GL_TEXTURE_2D);
}

Sample uploadFrame(unsigned count, unsigned frame)
{
    const auto start = Clock::now();
    hwvulkan::beginFrame(kSize, kSize);
    require(hwvulkan::frameOpen(), "open Vulkan frame");
    const auto geometryStart = Clock::now();
    recordUploads(count, frame);
    const auto geometryEnd = Clock::now();
    require(hwvulkan::present(), std::string("present: ") + hwvulkan::lastError());
    const auto s = hwvulkan::lastFrameStats();
    require(s.imageUploads >= count, "every new texture must be uploaded");
    return {milliseconds(geometryEnd - geometryStart), s.prepareMs, s.recordMs, milliseconds(Clock::now() - start),
            s.draws, s.redundantPipelineBinds};
}

// Deferred and waited uploads must give the same image, with every texture visible.
void verifyUploads()
{
    for (unsigned count : kUploadCounts)
    {
        unsigned draws = 0;
        std::vector<unsigned char> images[2];
        for (bool deferred : {false, true})
        {
            hwvulkan::deferredUploads = deferred;
            images[deferred] = capture([count] { recordUploads(count, 7); }, false, draws);
        }
        hwvulkan::deferredUploads = true;
        require(images[0] == images[1], "deferred uploads change the image");
        size_t lit = 0;
        for (size_t p = 0; p < images[0].size(); p += 4) lit += images[0][p] || images[0][p + 1] || images[0][p + 2];
        require(lit == size_t(kSize) * kSize, "every uploaded texture must cover its cell");
        std::printf("# uploads %u textures per frame: deferred and waited images identical\n", count);
    }
}

double median(std::vector<double> v)
{
    std::sort(v.begin(), v.end());
    return v.empty() ? 0 : v[v.size() / 2];
}

double percentile95(std::vector<double> v)
{
    std::sort(v.begin(), v.end());
    return v.empty() ? 0 : v[std::min(v.size() - 1, v.size() * 95 / 100)];
}
}  // namespace

int main(int argc, char **argv) try
{
    const std::string revision = argc > 1 ? argv[1] : "unknown";
#if defined(NDEBUG)
    const char *flags = "release";
#else
    const char *flags = "debug";
#endif
#if !defined(_WIN32)
    SDL_SetMainReady();
#endif
    require(hwvulkan::initialize(hwvulkan::headlessWindow(), kSize, kSize), "initialize headless Vulkan");
    VkPhysicalDeviceDriverProperties driver{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceProperties2 device{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    device.pNext = &driver;
    vkGetPhysicalDeviceProperties2(hwvulkan::physical, &device);
    std::printf("# adapter=%s driver=%s %s surface=headless revision=%s build=%s\n",
                device.properties.deviceName, driver.driverName, driver.driverInfo, revision.c_str(), flags);

    const std::string suite = argc > 2 ? argv[2] : "all";
    require(suite == "all" || suite == "points" || suite == "fleet" || suite == "uploads",
            "suite must be all, points, fleet or uploads");
    const bool points = suite == "all" || suite == "points", fleets = suite == "all" || suite == "fleet",
               uploads = suite == "all" || suite == "uploads";
    if (points)
    {
        for (unsigned count : kCounts)
            for (const auto &variant : kVariants) verify(count, variant);
        std::printf("# images: all point variants match the reference exactly\n");
        verifyBatching();
    }
    if (fleets)
    {
        buildFleetAssets();
        verifyFleets();
    }
    if (uploads) verifyUploads();

    // Each scene's variants are measured in rotating order so drift affects them alike.
    std::printf("row,revision,build,scene,variant,items,draws,redundant_pipeline_binds,run,iteration,"
                "geometry_ms,prepare_ms,record_ms,cpu_ms,frame_ms\n");
    auto measure = [&](const std::string &scene, unsigned items, const std::vector<std::string> &variants,
                       const std::function<Sample(unsigned variant, unsigned iteration)> &render) {
        std::vector<std::vector<double>> cpu(variants.size());
        for (unsigned run = 0; run < kRuns; ++run)
            for (unsigned iteration = 0; iteration < kWarmup + kMeasured; ++iteration)
                for (unsigned k = 0; k < variants.size(); ++k)
                {
                    const unsigned v = (k + iteration) % variants.size();
                    const Sample s = render(v, iteration);
                    if (iteration < kWarmup) continue;
                    const double sum = s.geometry + s.prepare + s.record;
                    cpu[v].push_back(sum);
                    std::printf("sample,%s,%s,%s,%s,%u,%u,%u,%u,%u,%.4f,%.4f,%.4f,%.4f,%.4f\n", revision.c_str(), flags,
                                scene.c_str(), variants[v].c_str(), items, s.draws, s.redundantPipelines, run,
                                iteration - kWarmup, s.geometry, s.prepare, s.record, sum, s.frame);
                }
        for (unsigned v = 0; v < variants.size(); ++v)
        {
            require(cpu[v].size() == kRuns * kMeasured, "missing samples");
            std::printf("summary,%s,%s,%s,%s,%u,,,,,,,,median=%.4f,p95=%.4f\n", revision.c_str(), flags, scene.c_str(),
                        variants[v].c_str(), items, median(cpu[v]), percentile95(cpu[v]));
        }
    };
    if (points)
    {
        std::vector<std::string> names;
        for (const auto &variant : kVariants) names.push_back(variant.name);
        for (unsigned count : kCounts)
            measure("points2px", count, names, [count](unsigned v, unsigned) { return frame(count, kVariants[v]); });
    }
    if (fleets)
        for (unsigned ships : kFleets)
            for (bool moving : {false, true})
                measure(std::string("fleet_") + (moving ? "moving" : "fixed"), ships, {"cache_off", "cache_on", "resident", "instanced"},
                        [ships, moving](unsigned v, unsigned iteration) {
                            hwvulkan::bindingCache = v != 0;
                            hwvulkan::shipInstancing = v == 3;
                            return fleetFrame(ships, moving ? 15.0f + iteration * 2.0f : 15.0f, v >= 2);
                        });
    if (uploads)
        for (unsigned count : kUploadCounts)
            measure("uploads", count, {"waited", "deferred"}, [count](unsigned v, unsigned iteration) {
                hwvulkan::deferredUploads = v == 1;
                return uploadFrame(count, iteration);
            });
    hwvulkan::deferredUploads = true;
    hwvulkan::shipInstancing = false;
    hwvulkan::shutdown();
    require(hwvulkan::validationErrors == 0, "Vulkan validation errors");
    return 0;
}
catch (const std::exception &e)
{
    std::fprintf(stderr, "FAIL: %s\n", e.what());
    hwvulkan::shutdown();
    return 1;
}
