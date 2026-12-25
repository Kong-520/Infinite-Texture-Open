package com.vdl.kong520

import android.app.Activity
import android.app.AppComponentFactory
import android.content.Intent
import com.vdl.kong520.app.StartupGate

class MyComponentFactory : AppComponentFactory() {
    override fun instantiateActivity(loader: ClassLoader, name: String, intent: Intent?): Activity =
        StartupGate.beforeInstantiation(name, loader) ?: super.instantiateActivity(loader, name, intent)
}
