// Zirah for Mac: the app's own pages (setup, Settings, the window's cards)
// are drawn with USB Maker's look kit (ui/ in the app), so they wear
// Zirah's looks the same way. Pages call `zirah.post({act: …})`; the app
// answers with `window.fromMac(state)`.
import AppKit
import WebKit

final class WebPage: NSObject, WKScriptMessageHandler, WKNavigationDelegate {
    let view: WKWebView
    private var loaded = false
    private var pending: [[String: Any]] = []
    /// What the page asked for
    var onAct: (([String: Any]) -> Void)?

    init(page: String) {
        let config = WKWebViewConfiguration()
        let controller = WKUserContentController()
        config.userContentController = controller
        // Nothing from the internet: the pages are the app's own files
        config.websiteDataStore = .nonPersistent()
        view = WKWebView(frame: .zero, configuration: config)
        super.init()
        controller.add(WeakHandler(self), name: "zirah")
        controller.addUserScript(WKUserScript(source: "window.zirah = { post: (m) => window.webkit.messageHandlers.zirah.postMessage(m) };",
                                              injectionTime: .atDocumentStart, forMainFrameOnly: true))
        view.navigationDelegate = self
        view.setValue(false, forKey: "drawsBackground")
        view.allowsMagnification = false
        // (resourceURL can be relative to the bundle's address: made absolute, or the query part drops "file://")
        if let ui = Bundle.main.resourceURL?.appendingPathComponent("ui", isDirectory: true).absoluteURL {
            var parts = URLComponents(url: ui.appendingPathComponent("index.html"), resolvingAgainstBaseURL: true)!
            parts.queryItems = [URLQueryItem(name: "page", value: page)]
            view.loadFileURL(parts.url!, allowingReadAccessTo: ui)
        }
    }

    func send(_ state: [String: Any]) {
        guard loaded else { pending.append(state); return }
        guard let data = try? JSONSerialization.data(withJSONObject: state),
              let json = String(data: data, encoding: .utf8) else { return }
        view.evaluateJavaScript("window.fromMac && window.fromMac(\(json))", completionHandler: nil)
    }

    func webView(_ webView: WKWebView, didFinish navigation: WKNavigation!) {
        loaded = true
        let queued = pending
        pending = []
        queued.forEach(send)
    }

    // Links to the web (the website, Apple's help) open in the Mac's browser
    func webView(_ webView: WKWebView, decidePolicyFor action: WKNavigationAction, decisionHandler: @escaping (WKNavigationActionPolicy) -> Void) {
        if let url = action.request.url, url.scheme == "https" {
            NSWorkspace.shared.open(url)
            decisionHandler(.cancel)
            return
        }
        decisionHandler(url(action.request.url) ? .allow : .cancel)
    }
    private func url(_ u: URL?) -> Bool { u?.isFileURL == true || u?.scheme == "about" }

    func userContentController(_ c: WKUserContentController, didReceive message: WKScriptMessage) {
        if let m = message.body as? [String: Any] { onAct?(m) }
    }
}

/// WKUserContentController holds its handlers strongly: this breaks the loop
private final class WeakHandler: NSObject, WKScriptMessageHandler {
    weak var target: WKScriptMessageHandler?
    init(_ t: WKScriptMessageHandler) { target = t }
    func userContentController(_ c: WKUserContentController, didReceive m: WKScriptMessage) {
        target?.userContentController(c, didReceive: m)
    }
}
