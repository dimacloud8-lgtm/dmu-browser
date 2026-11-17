package com.dmmstudio.dmu.browser

import android.graphics.Bitmap
import android.net.Uri
import android.net.http.SslError
import android.os.Message
import android.view.View
import android.webkit.ConsoleMessage
import android.webkit.GeolocationPermissions
import android.webkit.JsPromptResult
import android.webkit.JsResult
import android.webkit.PermissionRequest
import android.webkit.RenderProcessGoneDetail
import android.webkit.SslErrorHandler
import android.webkit.ValueCallback
import android.webkit.WebChromeClient
import android.webkit.WebResourceError
import android.webkit.WebResourceRequest
import android.webkit.WebResourceResponse
import android.webkit.WebView
import android.webkit.WebViewClient
import java.io.ByteArrayInputStream

/** Thin adapters: every decision lives in [BrowserViewModel], so they stay easy to read and to audit. */
class DmuWebViewClient(private val vm: BrowserViewModel, private val tab: TabState) : WebViewClient() {

    override fun shouldOverrideUrlLoading(view: WebView, request: WebResourceRequest): Boolean {
        if (!request.isForMainFrame) return false
        return vm.onOverrideUrlLoading(tab, view, request.url.toString(), request.method, request.hasGesture(), request.requestHeaders)
    }

    override fun shouldInterceptRequest(view: WebView, request: WebResourceRequest): WebResourceResponse? {
        if (!vm.shouldBlockRequest(request.url.host.orEmpty())) return null
        tab.blockedCounter.incrementAndGet()
        return WebResourceResponse("text/plain", "utf-8", 403, "Blocked", emptyMap(), ByteArrayInputStream(ByteArray(0)))
    }

    override fun onPageStarted(view: WebView, url: String, favicon: Bitmap?) = vm.onPageStarted(tab, view, url)

    override fun onPageFinished(view: WebView, url: String) = vm.onPageFinished(tab, view, url)

    override fun doUpdateVisitedHistory(view: WebView, url: String, isReload: Boolean) = vm.onUrlChanged(tab, view, url)

    override fun onReceivedError(view: WebView, request: WebResourceRequest, error: WebResourceError) {
        if (request.isForMainFrame) vm.onMainFrameError(tab, view, request.url.toString(), error.errorCode, error.description?.toString().orEmpty())
    }

    // Certificate errors are never bypassable.
    override fun onReceivedSslError(view: WebView, handler: SslErrorHandler, error: SslError) {
        handler.cancel()
        vm.onSslError(tab, view, error.url.orEmpty())
    }

    override fun onRenderProcessGone(view: WebView, detail: RenderProcessGoneDetail): Boolean {
        vm.onRenderProcessGone(tab)
        return true
    }
}

class DmuChromeClient(private val vm: BrowserViewModel, private val tab: TabState) : WebChromeClient() {

    override fun onProgressChanged(view: WebView, newProgress: Int) = vm.onProgress(tab, newProgress)

    override fun onReceivedTitle(view: WebView, title: String?) = vm.onTitle(tab, title.orEmpty())

    override fun onPermissionRequest(request: PermissionRequest) = vm.onWebPermission(tab, request)

    override fun onGeolocationPermissionsShowPrompt(origin: String, callback: GeolocationPermissions.Callback) =
        vm.onGeolocation(tab, origin, callback)

    override fun onShowFileChooser(
        webView: WebView, filePathCallback: ValueCallback<Array<Uri>>, fileChooserParams: FileChooserParams,
    ): Boolean = vm.onFileChooser(filePathCallback, fileChooserParams)

    override fun onCreateWindow(view: WebView, isDialog: Boolean, isUserGesture: Boolean, resultMsg: Message): Boolean =
        vm.onCreateWindow(tab, isUserGesture, resultMsg)

    override fun onCloseWindow(window: WebView) = vm.onCloseWindow(window)

    override fun onShowCustomView(view: View, callback: CustomViewCallback) = vm.enterFullscreen(view, callback)

    override fun onHideCustomView() = vm.exitFullscreen()

    override fun onJsAlert(view: WebView, url: String, message: String, result: JsResult): Boolean =
        vm.showJsDialog(JsDialogRequest.Kind.Alert, url, message, "", result, null)

    override fun onJsConfirm(view: WebView, url: String, message: String, result: JsResult): Boolean =
        vm.showJsDialog(JsDialogRequest.Kind.Confirm, url, message, "", result, null)

    override fun onJsPrompt(view: WebView, url: String, message: String, defaultValue: String?, result: JsPromptResult): Boolean =
        vm.showJsDialog(JsDialogRequest.Kind.Prompt, url, message, defaultValue.orEmpty(), result, result)

    override fun onJsBeforeUnload(view: WebView, url: String, message: String, result: JsResult): Boolean {
        result.confirm() // never trap the user on a page
        return true
    }

    // Page console output is not needed and may contain user data.
    override fun onConsoleMessage(consoleMessage: ConsoleMessage): Boolean = true
}
