package com.vdl.kong520

import android.app.Application
import android.content.ContentProvider
import android.content.ContentValues
import android.database.Cursor
import android.net.Uri
import com.vdl.kong520.app.CrashCollector
import com.vdl.kong520.app.ModuleLifecycle

class ModuleInitProvider : ContentProvider() {
    override fun onCreate(): Boolean {
        val context = requireNotNull(context)
        CrashCollector.initialize(context)
        ModuleLifecycle.register(context.applicationContext as Application)
        return true
    }

    override fun query(uri: Uri, projection: Array<out String>?, selection: String?,
        selectionArgs: Array<out String>?, sortOrder: String?): Cursor? = null
    override fun getType(uri: Uri): String? = null
    override fun insert(uri: Uri, values: ContentValues?): Uri? = null
    override fun delete(uri: Uri, selection: String?, selectionArgs: Array<out String>?) = 0
    override fun update(uri: Uri, values: ContentValues?, selection: String?, selectionArgs: Array<out String>?) = 0
}
