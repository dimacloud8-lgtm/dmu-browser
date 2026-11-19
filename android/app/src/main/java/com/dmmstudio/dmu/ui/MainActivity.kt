package com.dmmstudio.dmu.ui

import android.app.SearchManager
import android.content.ComponentCallbacks2
import android.content.Intent
import android.os.Bundle
import android.view.WindowManager
import androidx.biometric.BiometricManager
import androidx.biometric.BiometricPrompt
import androidx.core.content.ContextCompat
import androidx.fragment.app.FragmentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.dmmstudio.dmu.browser.BrowserViewModel

class MainActivity : FragmentActivity() {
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

    private val exportLauncher = registerForActivityResult(ActivityResultContracts.CreateDocument("application/octet-stream")) { vm.onExportUri(it) }
    private val importLauncher = registerForActivityResult(ActivityResultContracts.OpenDocument()) { vm.onImportUri(it) }

    /** Strong biometrics (plus device credential on API 30+); false => caller uses the keyguard confirmation. */
    private fun showBiometric(title: String, onResult: (Boolean) -> Unit): Boolean {
        val authenticators = if (android.os.Build.VERSION.SDK_INT >= 30)
            BiometricManager.Authenticators.BIOMETRIC_STRONG or BiometricManager.Authenticators.DEVICE_CREDENTIAL
        else BiometricManager.Authenticators.BIOMETRIC_STRONG
        if (BiometricManager.from(this).canAuthenticate(authenticators) != BiometricManager.BIOMETRIC_SUCCESS) return false
        val info = BiometricPrompt.PromptInfo.Builder()
            .setTitle(title)
            .setSubtitle("Підтвердіть, що це ви")
            .setAllowedAuthenticators(authenticators)
            .apply { if (android.os.Build.VERSION.SDK_INT < 30) setNegativeButtonText("Скасувати") }
            .build()
        val prompt = BiometricPrompt(this, ContextCompat.getMainExecutor(this), object : BiometricPrompt.AuthenticationCallback() {
            override fun onAuthenticationSucceeded(result: BiometricPrompt.AuthenticationResult) = onResult(true)
            override fun onAuthenticationError(errorCode: Int, errString: CharSequence) = onResult(false)
        })
        prompt.authenticate(info)
        return true
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        vm.attachActivity(this)
        vm.launchFileChooser = { fileLauncher.launch(it) }
        vm.launchVoice = { voiceLauncher.launch(it) }
        vm.launchAuth = { authLauncher.launch(it) }
        vm.launchBiometric = ::showBiometric
        vm.launchExport = { exportLauncher.launch(it) }
        vm.launchImport = { importLauncher.launch(arrayOf("*/*")) }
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
        // У PiP відео має продовжуватися: сторінку не призупиняємо. onPause приходить раніше за зміну режиму,
        // тому орієнтуємося ще й на прапорець pipRequested.
        vm.onForeground(false, keepPage = vm.pipRequested || isInPictureInPictureMode)
        super.onPause()
    }

    /** Під час повноекранного відео вихід із застосунку (Home) переводить його в PiP. */
    override fun onUserLeaveHint() {
        super.onUserLeaveHint()
        if (vm.customView != null && vm.settings.videoPip) enterPictureInPicture(this, vm)
    }

    override fun onPictureInPictureModeChanged(isInPictureInPictureMode: Boolean, newConfig: android.content.res.Configuration) {
        super.onPictureInPictureModeChanged(isInPictureInPictureMode, newConfig)
        vm.inPip = isInPictureInPictureMode
        if (!isInPictureInPictureMode) {
            vm.pipRequested = false
            // PiP закрито хрестиком: застосунок не повернувся на екран, тож призупиняємо сторінку.
            if (!lifecycle.currentState.isAtLeast(androidx.lifecycle.Lifecycle.State.STARTED)) vm.onForeground(false)
        }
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
