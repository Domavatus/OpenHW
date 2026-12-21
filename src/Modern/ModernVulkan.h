#pragma once
#include "ModernGraphics.h"
#include "ModernRayScene.h"
#include "ModernCompositeScene.h"

// The native Vulkan replay consumes the same recorder as DirectX. It owns its
// device, WSI, allocations and SPIR-V pipelines; no DirectX translation DLLs.
namespace hwvulkan {
#if defined(HW_ENABLE_VULKAN)
bool active();
bool initialize(void *window, unsigned width, unsigned height);
void shutdown();
void beginFrame(unsigned width, unsigned height);
bool frameOpen();
bool present();
bool requestFrameCapture(HWModernFrameCapture callback,void *user);
bool raytracingSupported();
bool rayReconstructionSupported();
bool rayFrameSubmitted();
bool queryCapabilities(HWModernGraphicsCapabilities &capabilities);
bool reconstructionActive();
const char *reconstructionName();
int frameGenerationStatus(int requested);
const char *frameGenerationReason(int requested);
unsigned long long presentedFrames();
// Linux test tools: pass to initialize() to render through VK_EXT_headless_surface.
inline void *headlessWindow(){static char token;return &token;}
// Statistics of the last present(). Times are CPU time: preparation before image
// acquisition, then upload and raster command recording; acquire, submit and waits
// are excluded. Counts cover the raster replay; streamed bytes are the frame's
// vertices, indices and raster constants. Image uploads and idle waits count
// everything since the previous present(). GPU pass times, named by gpuPassNames,
// belong to the frame that last used this flight slot; they are read after its
// normal fence wait and are zero when the device has no timestamps.
constexpr const char *gpuPassNames[]={"rays","shadows","raster","dust_volume","god_rays","dust_screen","reconstruction","final","tail"};
constexpr unsigned kGpuPasses=sizeof gpuPassNames/sizeof *gpuPassNames;
struct FrameStats{
    double prepareMs=0,recordMs=0,gpuMs[kGpuPasses]={};
    unsigned draws=0,pipelineBinds=0,redundantPipelineBinds=0,vertexBufferBinds=0,imageUploads=0,idleWaits=0;
    unsigned long long streamedBytes=0,imageUploadBytes=0;
    // Immutable hull runs: first-use uploads this frame, runs streamed because
    // device memory was refused, and bytes resident in device memory.
    unsigned geometryUploads=0,geometryStreamed=0;
    unsigned long long geometryUploadBytes=0,residentGeometryBytes=0;
    // Hulls drawn by instanced calls instead of a draw of their own.
    unsigned instancedHulls=0;
};
FrameStats lastFrameStats();
// Within one raster pass, skip re-binding an unchanged pipeline, vertex or index
// buffer, viewport or scissor. On unless HW_VULKAN_BIND_CACHE=0; tests may toggle it.
extern bool bindingCache;
// Draw registered hull runs from device-resident buffers. On unless
// HW_VULKAN_PERSISTENT_GEOMETRY=0, which keeps them on the immediate path.
extern bool persistentGeometry;
// Record image uploads into one batch submitted ahead of the next frame. On unless
// HW_VULKAN_DEFERRED_UPLOADS=0, which submits each upload and waits for the queue.
extern bool deferredUploads;
// Draw repeated opaque hulls as one instanced call each. Off unless
// HW_VULKAN_INSTANCING=1: in the game the grouping costs about what it saves.
extern bool shipInstancing;
using ReadRayMaterial=bool(*)(unsigned,hwmodern::RayMaterialImage&);
using ReadRasterMaterial=bool(*)(const void*,hwmodern::RayMaterialImage&);
void setRasterMaterialReader(ReadRasterMaterial reader);
const char *lastError();
void setRayScene(const hwmodern::RaySceneSnapshot *scene,ReadRayMaterial read);
void setCompositeScene(const hwmodern::CompositeSceneSnapshot *scene);
void setRasterLighting(const std::vector<hwmodern::ResolvedSceneLight>& lights,
    float exposure,float strength,float receiverBias,float normalBias,float reflectivity,float environment);
void setVSync(int mode);
void beginScene(const float *view);
void endScene();
void setSun(bool valid,const float *direction,const float *color,const float *ambient,
    float sunStrength,float ambientStrength);
void setFrameLighting(const HWModernMapLightEmitter *,unsigned,
    const HWModernMissionLightEmitter *,unsigned,const HWModernDynamicLightEmitter *,unsigned,
    bool,float,float,float,float,float,float,float);
void registerMaterial(const void *,const char *,unsigned,unsigned,const unsigned *,const unsigned *,const unsigned *,const unsigned *);
bool aliasMaterial(const void *,const char *);
void unregisterMaterial(const void *);
#else
inline bool active(){return false;}
inline void shutdown(){}
#endif
}
