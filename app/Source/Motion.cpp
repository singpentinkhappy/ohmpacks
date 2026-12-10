#define JUCE_CORE_INCLUDE_JNI_HELPERS 1 // the JNI helpers (LocalRef, CreateJavaInterface...) on Android

#include "Motion.h"

#include <juce_core/juce_core.h>

#include <atomic>

#if ! JUCE_IOS // iOS: MotionIOS.mm

namespace motion {

#if JUCE_ANDROID

namespace {

std::atomic<float> ax {0.0f}, ay {0.0f}, az {0.0f};
std::atomic<bool> fresh {false};

// android.hardware.SensorEventListener, answered in C++.
class SensorListener final : public juce::AndroidInterfaceImplementer {
    jobject invoke(jobject proxy, jobject method, jobjectArray args) override
    {
        auto* env = juce::getEnv();
        const auto name = juce::juceString(static_cast<jstring>(env->CallObjectMethod(method, juce::JavaMethod.getName)));
        if (name == "onSensorChanged" && args != nullptr && env->GetArrayLength(args) == 1) {
            juce::LocalRef<jobject> event(env->GetObjectArrayElement(args, 0));
            juce::LocalRef<jclass> cls(env->GetObjectClass(event.get()));
            const jfieldID valuesField = env->GetFieldID(cls.get(), "values", "[F");
            if (valuesField != nullptr) {
                juce::LocalRef<jfloatArray> values(static_cast<jfloatArray>(env->GetObjectField(event.get(), valuesField)));
                if (values.get() != nullptr && env->GetArrayLength(values.get()) >= 3) {
                    jfloat v[3] = {};
                    env->GetFloatArrayRegion(values.get(), 0, 3, v);
                    constexpr float g = 9.80665f;
                    ax = v[0] / g;
                    ay = v[1] / g;
                    az = v[2] / g;
                    fresh = true;
                }
            }
            return nullptr;
        }
        if (name == "onAccuracyChanged") return nullptr;
        return AndroidInterfaceImplementer::invoke(proxy, method, args);
    }
};

// Never destroyed: deleting a JNI reference at process exit can find no Java thread.
juce::GlobalRef& manager = *new juce::GlobalRef();
juce::GlobalRef& listener = *new juce::GlobalRef();

bool clearException(JNIEnv* env)
{
    if (!env->ExceptionCheck()) return false;
    env->ExceptionClear();
    return true;
}

} // namespace

bool start()
{
    if (listener.get() != nullptr) return true;
    auto* env = juce::getEnv();
    auto context = juce::getAppContext();
    if (env == nullptr || context.get() == nullptr) return false;
    juce::LocalRef<jclass> contextClass(env->GetObjectClass(context.get()));
    const jmethodID getService = env->GetMethodID(contextClass.get(), "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;");
    if (clearException(env) || getService == nullptr) return false;
    juce::LocalRef<jobject> sm(env->CallObjectMethod(context.get(), getService, juce::javaString("sensor").get()));
    if (clearException(env) || sm.get() == nullptr) return false;
    juce::LocalRef<jclass> smClass(env->GetObjectClass(sm.get()));
    const jmethodID getDefault = env->GetMethodID(smClass.get(), "getDefaultSensor", "(I)Landroid/hardware/Sensor;");
    if (clearException(env) || getDefault == nullptr) return false;
    juce::LocalRef<jobject> sensor(env->CallObjectMethod(sm.get(), getDefault, static_cast<jint>(1))); // TYPE_ACCELEROMETER
    if (clearException(env) || sensor.get() == nullptr) return false;
    auto proxy = juce::CreateJavaInterface(new SensorListener(), "android/hardware/SensorEventListener");
    const jmethodID reg = env->GetMethodID(smClass.get(), "registerListener",
                                           "(Landroid/hardware/SensorEventListener;Landroid/hardware/Sensor;I)Z");
    if (clearException(env) || reg == nullptr) return false;
    const jboolean ok = env->CallBooleanMethod(sm.get(), reg, proxy.get(), sensor.get(), static_cast<jint>(1)); // SENSOR_DELAY_GAME
    if (clearException(env) || !ok) return false;
    manager = juce::GlobalRef(sm);
    listener = juce::GlobalRef(proxy);
    return true;
}

void stop()
{
    if (listener.get() == nullptr || manager.get() == nullptr) return;
    auto* env = juce::getEnv();
    juce::LocalRef<jclass> smClass(env->GetObjectClass(manager.get()));
    const jmethodID unreg = env->GetMethodID(smClass.get(), "unregisterListener", "(Landroid/hardware/SensorEventListener;)V");
    if (unreg != nullptr) env->CallVoidMethod(manager.get(), unreg, listener.get());
    clearException(env);
    listener.clear();
    manager.clear();
    fresh = false;
}

bool read(float& x, float& y, float& z)
{
    if (!fresh) return false;
    x = ax;
    y = ay;
    z = az;
    return true;
}

#else // desktop

bool start() { return false; }
void stop() {}
bool read(float&, float&, float&) { return false; }

#endif

} // namespace motion

#endif
