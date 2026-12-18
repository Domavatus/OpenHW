// Synthetic Vulkan point benchmark: no game data, no ray tracing, no desktop input.
// Draws two-pixel GL_POINTS on a 64x64 grid through the production recorder and
// Vulkan replay, checks every pixel, then times CPU preparation and recording.
#include "../src/Modern/LegacyD3D12GL.cpp"
#include <algorithm>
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

struct Sample { double geometry, prepare, record, frame; unsigned draws; };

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
    const auto timings = hwvulkan::lastFrameTimings();
    return {milliseconds(geometryEnd - geometryStart), timings.prepareMs, timings.recordMs,
            milliseconds(Clock::now() - start), draws};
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
std::vector<unsigned char> capture(const std::function<void()> &record, bool batch, unsigned &draws)
{
    gBatchPoints = batch;
    hwvulkan::testReadback = true;
    hwvulkan::beginFrame(kSize, kSize);
    require(hwvulkan::frameOpen(), "open Vulkan frame");
    record();
    draws = drawCommands();
    auto &slot = hwvulkan::frames[hwvulkan::frameIndex];
    require(hwvulkan::present(), std::string("present: ") + hwvulkan::lastError());
    hwvulkan::testReadback = false;
    gBatchPoints = false;
    const auto *data = static_cast<const unsigned char *>(slot.readback.mapped);
    const bool bgra = hwvulkan::format == VK_FORMAT_B8G8R8A8_UNORM;
    std::vector<unsigned char> rgba(kSize * kSize * 4);
    for (unsigned p = 0; p < kSize * kSize; ++p)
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

    for (unsigned count : kCounts)
        for (const auto &variant : kVariants) verify(count, variant);
    std::printf("# images: all variants match the reference exactly\n");
    verifyBatching();

    std::printf("row,revision,build,scene,variant,points,draws,run,iteration,geometry_ms,prepare_ms,record_ms,cpu_ms,frame_ms\n");
    for (unsigned count : kCounts)
    {
        std::vector<double> cpu[std::size(kVariants)];
        for (unsigned run = 0; run < kRuns; ++run)
            for (unsigned iteration = 0; iteration < kWarmup + kMeasured; ++iteration)
                for (unsigned k = 0; k < std::size(kVariants); ++k)
                {
                    const unsigned v = (k + iteration) % std::size(kVariants);  // rotate the order
                    const Sample s = frame(count, kVariants[v]);
                    if (iteration < kWarmup) continue;
                    const double sum = s.geometry + s.prepare + s.record;
                    cpu[v].push_back(sum);
                    std::printf("sample,%s,%s,points2px,%s,%u,%u,%u,%u,%.4f,%.4f,%.4f,%.4f,%.4f\n", revision.c_str(),
                                flags, kVariants[v].name, count, s.draws, run, iteration - kWarmup, s.geometry,
                                s.prepare, s.record, sum, s.frame);
                }
        for (unsigned v = 0; v < std::size(kVariants); ++v)
        {
            require(cpu[v].size() == kRuns * kMeasured, "missing samples");
            std::printf("summary,%s,%s,points2px,%s,%u,,,,,,,median=%.4f,p95=%.4f\n", revision.c_str(), flags,
                        kVariants[v].name, count, median(cpu[v]), percentile95(cpu[v]));
        }
    }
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
