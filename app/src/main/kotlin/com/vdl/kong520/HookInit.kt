package com.vdl.kong520

import android.app.Application
import android.app.Activity
import android.app.Instrumentation
import android.content.Context
import android.content.ContextWrapper
import android.content.Intent
import android.os.Bundle
import android.util.Log
import com.vdl.kong520.app.CrashCollector
import com.vdl.kong520.app.ModuleLifecycle
import com.vdl.kong520.app.NativeLibraries
import com.vdl.kong520.app.StartupGate
import com.vdl.kong520.bridge.Native
import com.vdl.kong520.bridge.NativeHost
import com.vdl.kong520.bridge.nativeData
import de.robv.android.xposed.IXposedHookLoadPackage
import de.robv.android.xposed.IXposedHookZygoteInit
import de.robv.android.xposed.XC_MethodHook
import de.robv.android.xposed.XposedHelpers
import de.robv.android.xposed.callbacks.XC_LoadPackage
import java.io.File
import org.json.JSONObject

class HookInit : IXposedHookZygoteInit, IXposedHookLoadPackage {
    companion object {
        private var commonHooksInstalled = false
        private val hiddenClasses = listOf(
            "net.peach.modern", "org.lsposed.ycqin", "org.lsposed.lspatch", "org.lsposed.npatch",
            "org.lsposed.onpatch", "org.lsposed.opatch", "org.galaxynext.lspatch",
            "org.galaxynext.neopatch", "org.galaxynext.npatch", "com.atlas.client",
            "com.vdl.galaxy", "com.vdl.kong520", "org.Infinite.revised", "org.Infinite.manager",
            "org.Infinite.lspatch"
        )
    }

    override fun initZygote(parameters: IXposedHookZygoteInit.StartupParam) {
        NativeLibraries.moduleApk = parameters.modulePath
    }

    override fun handleLoadPackage(parameters: XC_LoadPackage.LoadPackageParam) {
        if (!commonHooksInstalled) {
            installCommonHooks()
            commonHooksInstalled = true
        }
        hookPushService(parameters.classLoader)
        if (parameters.packageName == parameters.processName &&
            File(parameters.appInfo.nativeLibraryDir, "libminecraftpe.so").isFile) {
            installGameHooks(parameters.classLoader)
        }
    }

    private fun installCommonHooks() {
        XposedHelpers.findAndHookMethod(Instrumentation::class.java, "newActivity",
            ClassLoader::class.java, String::class.java, Intent::class.java,
            object : XC_MethodHook() {
                override fun beforeHookedMethod(parameter: MethodHookParam) {
                    StartupGate.beforeInstantiation(parameter.args[1] as String,
                        parameter.args[0] as ClassLoader)?.let { parameter.result = it }
                }
            })
        XposedHelpers.findAndHookMethod(Class::class.java, "forName", String::class.java,
            Boolean::class.javaPrimitiveType, ClassLoader::class.java, object : XC_MethodHook() {
                override fun beforeHookedMethod(parameter: MethodHookParam) {
                    val name = parameter.args[0] as String
                    if (hiddenClasses.any(name::contains)) parameter.throwable = ClassNotFoundException()
                }
            })
        XposedHelpers.findAndHookMethod(Activity::class.java, "onCreate", Bundle::class.java,
            object : XC_MethodHook() {
                override fun afterHookedMethod(parameter: MethodHookParam) {
                    ModuleLifecycle.onActivityCreated(parameter.thisObject as Activity, parameter.args[0] as Bundle?)
                }
            })
        XposedHelpers.findAndHookMethod(Activity::class.java, "onResume", object : XC_MethodHook() {
            override fun afterHookedMethod(parameter: MethodHookParam) {
                ModuleLifecycle.onActivityResumed(parameter.thisObject as Activity)
            }
        })
        XposedHelpers.findAndHookMethod(Activity::class.java, "onPause", object : XC_MethodHook() {
            override fun beforeHookedMethod(parameter: MethodHookParam) {
                ModuleLifecycle.onActivityPaused(parameter.thisObject as Activity)
            }
        })
        XposedHelpers.findAndHookMethod(Activity::class.java, "onDestroy", object : XC_MethodHook() {
            override fun beforeHookedMethod(parameter: MethodHookParam) {
                ModuleLifecycle.onActivityDestroyed(parameter.thisObject as Activity)
            }
        })
    }

    private fun installGameHooks(loader: ClassLoader) {
        XposedHelpers.findAndHookMethod(Thread::class.java, "setDefaultUncaughtExceptionHandler",
            Thread.UncaughtExceptionHandler::class.java, object : XC_MethodHook() {
                override fun beforeHookedMethod(parameter: MethodHookParam) {
                    parameter.args[0] = CrashCollector.continueWith(
                        parameter.args[0] as Thread.UncaughtExceptionHandler?)
                }
            })
        XposedHelpers.findAndHookMethod(ContextWrapper::class.java, "attachBaseContext",
            Context::class.java, object : XC_MethodHook() {
                override fun afterHookedMethod(parameter: MethodHookParam) {
                    val context = parameter.args[0] as Context
                    CrashCollector.initialize(context)
                    if (parameter.thisObject is Application) {
                        ModuleLifecycle.register(parameter.thisObject as Application)
                    }
                }
            })
        val unifix = XposedHelpers.findClassIfExists("com.netease.ntunisdk.unifix.UniFixBase", loader)
        if (unifix != null) {
            XposedHelpers.findAndHookMethod(unifix, "a", Context::class.java, object : XC_MethodHook() {
                override fun afterHookedMethod(parameter: MethodHookParam) {
                    val result = parameter.result as? String ?: return
                    NativeHost.load(parameter.args[0] as Context)
                    parameter.result = nativeData(Native.action("network", "rewriteUniFixUrl",
                        JSONObject().put("url", result).toString())).getString("url")
                }
            })
        }
    }

    private fun hookPushService(loader: ClassLoader) {
        val service = XposedHelpers.findClassIfExists(
            "com.netease.pushservice.PushService", loader) ?: return
        val observer = object : XC_MethodHook() {
            override fun beforeHookedMethod(parameter: MethodHookParam) {
                Log.d("PushService", "${parameter.method.name} hook before")
            }
            override fun afterHookedMethod(parameter: MethodHookParam) {
                Log.d("PushService", "${parameter.method.name} hook after")
            }
        }
        XposedHelpers.findAndHookMethod(service, "onCreate", observer)
        XposedHelpers.findAndHookMethod(service, "onStartCommand", Intent::class.java,
            Int::class.javaPrimitiveType, Int::class.javaPrimitiveType, observer)
    }
}
