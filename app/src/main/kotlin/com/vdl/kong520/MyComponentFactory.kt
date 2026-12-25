package com.vdl.kong520

import android.app.Activity
import android.app.AppComponentFactory
import android.app.Application
import android.app.Service
import android.content.BroadcastReceiver
import android.content.ContentProvider
import android.content.Intent
import com.vdl.kong520.app.ModuleLifecycle
import com.vdl.kong520.app.StartupGate

class MyComponentFactory : AppComponentFactory() {
    companion object {
        private const val HOST_CORE_FACTORY = "androidx.core.app.CoreComponentFactory"
    }

    @Volatile private var hostDelegate: AppComponentFactory? = null
    @Volatile private var delegateResolved = false

    private fun resolveHostDelegate(loader: ClassLoader): AppComponentFactory? = try {
        val type = Class.forName(HOST_CORE_FACTORY, false, loader)
        type.getDeclaredConstructor().newInstance() as AppComponentFactory
    } catch (_: ClassNotFoundException) {
        null
    }

    private fun delegate(loader: ClassLoader): AppComponentFactory? {
        if (delegateResolved) return hostDelegate
        synchronized(this) {
            if (!delegateResolved) {
                hostDelegate = resolveHostDelegate(loader)
                delegateResolved = true
            }
            return hostDelegate
        }
    }

    override fun instantiateApplication(loader: ClassLoader, name: String): Application {
        val app = delegate(loader)?.instantiateApplication(loader, name)
            ?: super.instantiateApplication(loader, name)
        ModuleLifecycle.register(app)
        return app
    }

    override fun instantiateActivity(loader: ClassLoader, name: String, intent: Intent?): Activity =
        StartupGate.beforeInstantiation(name, loader)
            ?: delegate(loader)?.instantiateActivity(loader, name, intent)
            ?: super.instantiateActivity(loader, name, intent)

    override fun instantiateReceiver(loader: ClassLoader, name: String, intent: Intent?): BroadcastReceiver =
        delegate(loader)?.instantiateReceiver(loader, name, intent)
            ?: super.instantiateReceiver(loader, name, intent)

    override fun instantiateService(loader: ClassLoader, name: String, intent: Intent?): Service =
        delegate(loader)?.instantiateService(loader, name, intent)
            ?: super.instantiateService(loader, name, intent)

    override fun instantiateProvider(loader: ClassLoader, name: String): ContentProvider =
        delegate(loader)?.instantiateProvider(loader, name)
            ?: super.instantiateProvider(loader, name)
}
