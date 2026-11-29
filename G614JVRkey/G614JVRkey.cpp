// G614JVR N-Key report filter and virtual HID, derived from G614JVRkey (BSD-3-Clause).
#include <Headers/kern_api.hpp>
#include <Headers/kern_util.hpp>
#include <Headers/plugin_start.hpp>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOLocks.h>
#include <IOKit/hid/IOHIDDevice.h>
#include <kern/thread_call.h>

static const char *bootargOff[] {"-g614jvrkeyoff"};
static const char *bootargDebug[] {"-g614jvrkeydbg"};

static void pluginStart();

PluginConfiguration ADDPR(config) {
	xStringify(PRODUCT_NAME),
	parseModuleVersion(xStringify(MODULE_VERSION)),
	LiluAPI::AllowNormal,
	bootargOff,
	arrsize(bootargOff),
	bootargDebug,
	arrsize(bootargDebug),
	nullptr,
	0,
	static_cast<KernelVersion>(25),
	static_cast<KernelVersion>(25),
	pluginStart,
};

static const uint8_t descriptor[] = {
    0x05,0x01, 0x09,0x06, 0xa1,0x01, 0x85,0x01,
    0x05,0x07, 0x19,0x68, 0x29,0x6a, 0x15,0x00, 0x25,0x01,
    0x75,0x01, 0x95,0x03, 0x81,0x02, 0x95,0x05, 0x81,0x03,
    0xc0,
    0x05,0x0c, 0x09,0x01, 0xa1,0x01, 0x85,0x02,
    0x19,0x6f, 0x29,0x70, 0x15,0x00, 0x25,0x01,
    0x75,0x01, 0x95,0x02, 0x81,0x02, 0x95,0x06, 0x81,0x03, 0xc0
};

class G614VirtualHotkeys : public IOHIDDevice {
    OSDeclareDefaultStructors(G614VirtualHotkeys);

public:
    bool init(OSDictionary *properties = nullptr) override {
        if (!IOHIDDevice::init(properties))
            return false;
        loop = IOWorkLoop::workLoop();
        return loop != nullptr;
    }

    void free() override {
        OSSafeReleaseNULL(loop);
        IOHIDDevice::free();
    }

    IOWorkLoop *getWorkLoop() const override { return loop; }
    OSString *newProductString() const override {
        return OSString::withCString("G614JVR Hotkeys");
    }
    OSString *newTransportString() const override {
        return OSString::withCString("Virtual");
    }

    IOReturn newReportDescriptor(IOMemoryDescriptor **out) const override {
        *out = IOBufferMemoryDescriptor::withBytes(descriptor, sizeof(descriptor), kIODirectionOut);
        return *out ? kIOReturnSuccess : kIOReturnNoMemory;
    }

private:
    IOWorkLoop *loop {};
};

OSDefineMetaClassAndStructors(G614VirtualHotkeys, IOHIDDevice)

namespace {
constexpr uint32_t AsusVendorID = 0x0b05;
constexpr uint32_t NKeyProductID = 0x19b6;
constexpr uint8_t KbdReportID = 0x5a;
const char *pathIOHIDFamily[] {"/System/Library/Extensions/IOHIDFamily.kext/Contents/MacOS/IOHIDFamily"};
KernelPatcher::KextInfo kextIOHIDFamily {"com.apple.iokit.IOHIDFamily", pathIOHIDFamily,
    arrsize(pathIOHIDFamily), {true}, {}, KernelPatcher::KextInfo::Unloaded};

mach_vm_address_t orgHandleReportWithTime;
IOHIDDevice *volatile nkey;
IOSimpleLock *queueLock;
IOLock *workerLock;
thread_call_t worker;
uint8_t queue[32];
uint32_t queueHead, queueTail;
G614VirtualHotkeys *output;
uint8_t sentKeys, sentBrightness;
#define ROW(...) SYSLOG("g614jvrkey", __VA_ARGS__)

G614VirtualHotkeys *createOutput() {
    auto provider = IOService::getResourceService();
    auto device = new G614VirtualHotkeys;
    if (!device)
        return nullptr;
    if (!provider || !device->init() || !device->attach(provider)) {
        device->release();
        return nullptr;
    }
    if (!device->start(provider)) {
        device->detach(provider);
        device->release();
        return nullptr;
    }
    device->registerService();
    ROW("virtual keyboard published");
    return device;
}

bool sendReport(uint8_t id, uint8_t value) {
    const uint8_t bytes[] {id, value};
    auto report = IOBufferMemoryDescriptor::withBytes(bytes, sizeof(bytes), kIODirectionOut);
    if (!report)
        return false;
    auto result = output->handleReport(report, kIOHIDReportTypeInput, 0);
    report->release();
    if (result != kIOReturnSuccess)
        ROW("virtual HID report %u failed: 0x%x", id, result);
    return result == kIOReturnSuccess;
}

void runWorker(thread_call_param_t, thread_call_param_t) {
    IOLockLock(workerLock);
    if (nkey && !output) {
        output = createOutput();
        if (!output)
            ROW("unable to publish virtual keyboard");
    }
    while (true) {
        IOSimpleLockLock(queueLock);
        bool pending = queueHead != queueTail;
        auto code = pending ? queue[queueHead++ % arrsize(queue)] : 0;
        IOSimpleLockUnlock(queueLock);
        if (!pending)
            break;
        if (!output)
            continue;
        uint8_t keys = code == 0x7c ? 1 : code == 0xae ? 2 : code == 0x38 ? 4 : 0;
        uint8_t light = code == 0x20 ? 1 : code == 0x10 ? 2 : 0;
        if (keys != sentKeys && sendReport(1, keys))
            sentKeys = keys;
        if (light != sentBrightness && sendReport(2, light))
            sentBrightness = light;
    }
    IOLockUnlock(workerLock);
}

IOReturn wrapHandleReportWithTime(IOHIDDevice *that, uint64_t timeStamp, IOMemoryDescriptor *report,
    IOHIDReportType reportType, IOOptionBits options) {
    if (that == nkey && reportType == kIOHIDReportTypeInput && report) {
        const auto length = report->getLength();
        uint8_t bytes[3] {};
        if ((length == 3 || length == 6) && report->readBytes(0, bytes, sizeof(bytes)) == sizeof(bytes)) {
            if (length == 3 && bytes[0] == 0x02 && bytes[1] == 0x30 && bytes[2] == 0)
                return kIOReturnSuccess;
            if (length == 6 && bytes[0] == KbdReportID) {
                IOSimpleLockLock(queueLock);
                if (that == nkey) {
                    // A lost transition must not leave a virtual key held.
                    if (queueTail - queueHead == arrsize(queue)) {
                        queueHead = queueTail;
                        queue[queueTail++ % arrsize(queue)] = 0;
                    }
                    queue[queueTail++ % arrsize(queue)] = bytes[1];
                }
                IOSimpleLockUnlock(queueLock);
                thread_call_enter(worker);
            }
        }
    }
    return FunctionCast(wrapHandleReportWithTime, orgHandleReportWithTime)(that, timeStamp, report, reportType, options);
}

bool hasHotkeyReport(IOService *service) {
	auto descriptor = OSDynamicCast(OSData, service->getProperty(kIOHIDReportDescriptorKey));
	if (!descriptor)
		return false;
	auto bytes = static_cast<const uint8_t *>(descriptor->getBytesNoCopy());
	for (unsigned i = 0; i + 1 < descriptor->getLength(); i++)
		if (bytes[i] == 0x85 && bytes[i + 1] == KbdReportID)
			return true;
	return false;
}

bool nkeyPublished(void *, void *, IOService *service, IONotifier *) {
	auto device = OSDynamicCast(IOHIDDevice, service);
	if (!device || !hasHotkeyReport(device))
		return true;
	IOLockLock(workerLock);
	bool taken = nkey == nullptr;
	if (taken) {
		device->retain();
		IOSimpleLockLock(queueLock);
		nkey = device;
		IOSimpleLockUnlock(queueLock);
	}
	IOLockUnlock(workerLock);
	ROW("N-KEY %04x:%04x registry id 0x%llx %s", AsusVendorID, NKeyProductID, device->getRegistryEntryID(), taken ? "taken" : "ignored, one is taken");
	if (taken)
		thread_call_enter(worker);

	return true;
}

bool nkeyTerminated(void *, void *, IOService *service, IONotifier *) {
	IOLockLock(workerLock);
	IOHIDDevice *device = nullptr;
	if (service == nkey) {
		device = nkey;
		IOSimpleLockLock(queueLock);
		nkey = nullptr;
		queueHead = queueTail;
		queue[queueTail++ % arrsize(queue)] = 0;
		IOSimpleLockUnlock(queueLock);
		thread_call_enter(worker);
	}
	IOLockUnlock(workerLock);
	if (device) {
		ROW("N-KEY registry id 0x%llx terminated", device->getRegistryEntryID());
		device->release();
	}
	return true;
}

void watchKeyboard() {
	auto matching = IOService::serviceMatching("IOHIDDevice");
	auto properties = OSDictionary::withCapacity(2);
	auto vendor = OSNumber::withNumber(AsusVendorID, 32);
	auto product = OSNumber::withNumber(NKeyProductID, 32);
	bool ok = matching && properties && vendor && product && properties->setObject(kIOHIDVendorIDKey, vendor) &&
		properties->setObject(kIOHIDProductIDKey, product) && matching->setObject(gIOPropertyMatchKey, properties);
	if (ok)
		ok = IOService::addMatchingNotification(gIOFirstPublishNotification, matching, nkeyPublished, nullptr) &&
			IOService::addMatchingNotification(gIOTerminatedNotification, matching, nkeyTerminated, nullptr);
	OSSafeReleaseNULL(vendor);
	OSSafeReleaseNULL(product);
	OSSafeReleaseNULL(properties);
	OSSafeReleaseNULL(matching);
	if (!ok)
		SYSLOG("g614jvrkey", "cannot watch for the keyboard");
}

void processKext(void *, KernelPatcher &patcher, size_t index, mach_vm_address_t address, size_t size) {
	if (index != kextIOHIDFamily.loadIndex)
		return;
	KernelPatcher::RouteRequest request {"__ZN18AppleUserHIDDevice20handleReportWithTimeEyP18IOMemoryDescriptor15IOHIDReportTypej",
		wrapHandleReportWithTime, orgHandleReportWithTime};
	bool routed = patcher.routeMultiple(index, &request, 1, address, size);
	SYSLOG("g614jvrkey", "AppleUserHIDDevice::handleReportWithTime %s", routed ? "routed" : "not routed: the keys stay unhandled");
	if (!routed)
		patcher.clearError();
}

}	// namespace

static void pluginStart() {
	queueLock = IOSimpleLockAlloc();
	workerLock = IOLockAlloc();
	worker = thread_call_allocate(runWorker, nullptr);
	if (!queueLock || !workerLock || !worker) {
		SYSLOG("g614jvrkey", "allocation failed");
		return;
	}
	lilu.onKextLoadForce(&kextIOHIDFamily, 1, processKext);
	watchKeyboard();
}
