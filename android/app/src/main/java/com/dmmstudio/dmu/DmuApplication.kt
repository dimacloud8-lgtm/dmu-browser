package com.dmmstudio.dmu

import android.app.Application
import com.dmmstudio.dmu.data.AppContainer

class DmuApplication : Application() {
    lateinit var container: AppContainer
        private set

    override fun onCreate() {
        super.onCreate()
        container = AppContainer(this)
    }
}
