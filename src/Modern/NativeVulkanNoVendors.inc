// Builds without the Windows-only DLSS, XeSS and FidelityFX runtimes.
// Reconstruction resolves to FXAA at display resolution; frames are presented
// straight through the ordinary Vulkan swapchain.
bool nativeRrSupported=false;
constexpr bool fidelityGenerationEnabled=false,fidelityGenerationPrepared=false;
constexpr void *fidelitySwap=nullptr;
int reconstructionMode=0;
int nativeResolvedAA=HW_MODERN_AA_OFF;
bool nativeReconstructionActive=false,nativePendingReconstruction=false,nativeGenerationFailed=false;
const char *nativeGenerationFailure="Frame generation is unavailable on this platform.";
unsigned long long generatedCallbacks=0,nativePresentCount=0,fidelityUpscaleDispatches=0;
unsigned long long nativeDlssDispatches=0,nativeRrDispatches=0;
std::chrono::steady_clock::time_point previousNativeFrame{};
float nativeFrameDelta=16.6667f;
unsigned long long nativeFrameSerial=0;
void appendExtension(std::vector<const char*> &extensions,const char *name) {
    for(auto existing:extensions)if(!std::strcmp(existing,name))return;
    extensions.push_back(name);
}
void releaseNativeReconstruction(){}
void resizeReconstructionTargets() {
    const int requested=compositeScene?compositeScene->antiAliasing:0;
    reconstructionMode=requested;
    nativeResolvedAA=requested==HW_MODERN_AA_OFF?HW_MODERN_AA_OFF:HW_MODERN_AA_FXAA;
    reconstructionWidth=extent.width;reconstructionHeight=extent.height;
    if(sceneInputWidth==extent.width&&sceneInputHeight==extent.height&&resolvedScene)return;
    check(vkDeviceWaitIdle(device),"resize native scene targets");
    if(sceneFramebuffer)vkDestroyFramebuffer(device,sceneFramebuffer,nullptr);sceneFramebuffer={};sceneInput.reset();resolvedScene.reset();
    sceneInputWidth=extent.width;sceneInputHeight=extent.height;
    const auto usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    sceneInput=createImage(extent.width,extent.height,1,VK_FORMAT_R16G16B16A16_SFLOAT,usage,VK_IMAGE_ASPECT_COLOR_BIT);
    sceneFramebuffer=framebuffer(hdrPass,&sceneInput->view,1,extent.width,extent.height);
    resolvedScene=createImage(extent.width,extent.height,1,VK_FORMAT_R16G16B16A16_SFLOAT,usage,VK_IMAGE_ASPECT_COLOR_BIT);resolvedInitialized=false;
}
bool evaluateNativeReconstruction(VkCommandBuffer,NativePresenterConstants&){return false;}
bool usingFidelitySwapchain(){return false;}
void releaseNativeFrameGeneration(){}
bool createFidelitySwapchain(const VkSwapchainCreateInfoKHR&){return false;}
void destroyFidelitySwapchain(){}
void recordNativeFrameGeneration(VkCommandBuffer,const NativePresenterConstants&){}
VkResult nativeSwapchainImages(uint32_t *count,VkImage *images){return vkGetSwapchainImagesKHR(device,swapchain,count,images);}
VkResult nativeAcquireImage(VkSemaphore semaphore,uint32_t *index){return vkAcquireNextImageKHR(device,swapchain,UINT64_MAX,semaphore,VK_NULL_HANDLE,index);}
VkResult nativePresent(const VkPresentInfoKHR *info) {
    const auto result=vkQueuePresentKHR(queue,info);
    if(result==VK_SUCCESS||result==VK_SUBOPTIMAL_KHR)++nativePresentCount;
    return result;
}
