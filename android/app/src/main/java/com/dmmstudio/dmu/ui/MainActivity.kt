package com.dmmstudio.dmu.ui

import android.app.SearchManager
import android.content.ComponentCallbacks2
import android.content.Intent
import android.os.Bundle
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.dmmstudio.dmu.browser.BrowserViewModel

class MainActivity : ComponentActivity() {
    private val vm: BrowserViewModel by viewModels()
    private var runtimeCallback: ((Boolean) -> Unit)? = null

    private val permissionLauncher = registerForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { result ->
        runtimeCallback?.invoke(result.values.any { it })
        runtimeCallback = null
    }
    private val fileLauncher = registerForActivityResult(ActivityResultContracts.StartActivityForResult()) {
        vm.onFileChooserResult(it.resultCode, it.data)
    }

    private val voiceLauncher = registerForActivityResult(ActivityResultContracts.StartActivityForResult()) {
        vm.onVoiceResult(it.resultCode, it.data)
    }

    private val authLauncher = registerForActivityResult(ActivityResultContracts.StartActivityForResult()) {
        vm.onAuthResult(it.resultCode)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        vm.attachActivity(this)
        vm.launchFileChooser = { fileLauncher.launch(it) }
        vm.launchVoice = { voiceLauncher.launch(it) }
        vm.launchAuth = { authLauncher.launch(it) }
        vm.requestRuntimePermissions = { permissions, callback ->
            runtimeCallback = callback
            permissionLauncher.launch(permissions)
        }
        setContent {
            val settings by vm.settingsFlow.collectAsStateWithLifecycle()
            // Private and Tor tabs: hide content from screenshots and the recents screen.
            val isolated = vm.selected?.isIsolated == true
            SideEffect {
                if (isolated) window.setFlags(WindowManager.LayoutParams.FLAG_SECURE, WindowManager.LayoutParams.FLAG_SECURE)
                else window.clearFlags(WindowManager.LayoutParams.FLAG_SECURE)
            }
            DmuTheme(settings) { BrowserApp(vm, settings) }
        }
        if (savedInstanceState == null) handleIntent(intent)
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        handleIntent(intent)
    }

    private fun handleIntent(intent: Intent?) {
        when (intent?.action) {
            Intent.ACTION_VIEW -> intent.data?.toString()?.let(vm::openUrl)
            Intent.ACTION_SEND -> intent.getStringExtra(Intent.EXTRA_TEXT)?.let(vm::openUrl)
            Intent.ACTION_WEB_SEARCH -> intent.getStringExtra(SearchManager.QUERY)?.let(vm::openUrl)
        }
    }

    override fun onResume() {
        super.onResume()
        vm.onForeground(true)
    }

    override fun onPause() {
        vm.onForeground(false)
        super.onPause()
    }

    override fun onTrimMemory(level: Int) {
        super.onTrimMemory(level)
        if (level >= ComponentCallbacks2.TRIM_MEMORY_BACKGROUND) vm.onTrimMemory()
    }

    override fun onDestroy() {
        vm.detachActivity(this)
        if (isFinishing) vm.onExit()
        super.onDestroy()
    }
}
