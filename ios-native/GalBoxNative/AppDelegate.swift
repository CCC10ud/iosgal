import UIKit

@main
final class AppDelegate: UIResponder, UIApplicationDelegate {
    var window: UIWindow?

    func application(_ application: UIApplication,
                     didFinishLaunchingWithOptions launchOptions: [UIApplication.LaunchOptionsKey: Any]?) -> Bool {
        // Galgame reading is a long idle activity: keep the screen awake.
        application.isIdleTimerDisabled = true
        GalBoxSettings.registerDefaults()

        let window = UIWindow(frame: UIScreen.main.bounds)
        let nav = UINavigationController(rootViewController: LibraryViewController())
        nav.navigationBar.prefersLargeTitles = true
        nav.navigationBar.tintColor = UIColor(red: 0.45, green: 0.74, blue: 1.0, alpha: 1)
        window.rootViewController = nav
        window.makeKeyAndVisible()
        self.window = window

        // M298：冷启动时如果是从「文件」里点开的包，URL 在 launchOptions 里。
        // 这时 Library 还没 viewDidAppear，先交给 pending 存着，它出现时取走。
        if let url = launchOptions?[.url] as? URL {
            GalBoxExternalOpen.deliver([url])
        }
        return true
    }

    /// M298：「在文件里点 data.xp3 → 用 GalBox 打开」。以前完全没有这个入口 ——
    /// Info.plist 没声明类型，系统也就不会把 GalBox 列进「打开方式」，点了只会
    /// 回到同一个 App 或者什么都不发生。
    func application(_ app: UIApplication, open url: URL,
                     options: [UIApplication.OpenURLOptionsKey: Any] = [:]) -> Bool {
        GalBoxExternalOpen.deliver([url])
        return true
    }
}
