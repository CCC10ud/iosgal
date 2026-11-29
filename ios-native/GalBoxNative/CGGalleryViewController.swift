import UIKit

/// CG gallery for the open package. It only lists pictures the platform can
/// decode (PNG/JPG); Kirikiri's .tlg entries are filtered out in the bridge
/// instead of showing up as grey boxes.
final class CGGalleryViewController: UIViewController,
                                     UICollectionViewDataSource, UICollectionViewDelegate {

    private var entries: [String] = []
    private var thumbs = NSCache<NSString, UIImage>()
    private let collection: UICollectionView
    private let loadQueue = OperationQueue()
    private let emptyLabel = UILabel()

    init() {
        let layout = UICollectionViewFlowLayout()
        layout.minimumInteritemSpacing = 8
        layout.minimumLineSpacing = 10
        layout.sectionInset = UIEdgeInsets(top: 12, left: 12, bottom: 12, right: 12)
        collection = UICollectionView(frame: .zero, collectionViewLayout: layout)
        super.init(nibName: nil, bundle: nil)
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    override func viewDidLoad() {
        super.viewDidLoad()
        title = "CG 图库"
        view.backgroundColor = UIColor(red: 0.05, green: 0.06, blue: 0.10, alpha: 1)

        collection.backgroundColor = .clear
        collection.dataSource = self
        collection.delegate = self
        collection.register(CGCell.self, forCellWithReuseIdentifier: "cg")
        collection.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(collection)

        emptyLabel.text = "这个包里没有可显示的 CG（可能全是 .tlg，平台层暂无解码器）"
        emptyLabel.textColor = .secondaryLabel
        emptyLabel.font = .systemFont(ofSize: 14)
        emptyLabel.numberOfLines = 0
        emptyLabel.textAlignment = .center
        emptyLabel.isHidden = true
        emptyLabel.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(emptyLabel)

        NSLayoutConstraint.activate([
            collection.leadingAnchor.constraint(equalTo: view.leadingAnchor),
            collection.trailingAnchor.constraint(equalTo: view.trailingAnchor),
            collection.topAnchor.constraint(equalTo: view.topAnchor),
            collection.bottomAnchor.constraint(equalTo: view.bottomAnchor),
            emptyLabel.centerXAnchor.constraint(equalTo: view.centerXAnchor),
            emptyLabel.centerYAnchor.constraint(equalTo: view.centerYAnchor),
            emptyLabel.widthAnchor.constraint(lessThanOrEqualTo: view.widthAnchor, multiplier: 0.8)
        ])

        loadQueue.maxConcurrentOperationCount = 3
        thumbs.countLimit = 80
        // Presented as a sheet from the game screen: give it its own close.
        if presentingViewController != nil {
            navigationItem.leftBarButtonItem = UIBarButtonItem(
                barButtonSystemItem: .close, target: self, action: #selector(dismissSelf))
        }
        reload()
    }

    @objc private func dismissSelf() { dismiss(animated: true) }

    private func reload() {
        let all = GBEngineBridge.cgEntries()
        // Event CGs first; the save-thumbnail set is a fallback for packages
        // that keep their full CG in .tlg but still ship JPEG thumbnails.
        var ev: [String] = []
        var thum: [String] = []
        for item in all {
            guard let name = item["name"] as? String,
                  let dir = item["dir"] as? String else { continue }
            if dir.contains("evimage") { ev.append(name) }
            else if dir.contains("thum") { thum.append(name) }
        }
        entries = ev.isEmpty ? thum : ev
        entries.sort()
        collection.reloadData()
        emptyLabel.isHidden = !entries.isEmpty
        title = entries.isEmpty ? "CG 图库" : "CG 图库 · \(entries.count)"
    }

    // MARK: - data source

    func collectionView(_ collectionView: UICollectionView,
                        numberOfItemsInSection section: Int) -> Int { entries.count }

    func collectionView(_ collectionView: UICollectionView,
                        cellForItemAt indexPath: IndexPath) -> UICollectionViewCell {
        let cell = collectionView.dequeueReusableCell(withReuseIdentifier: "cg", for: indexPath)
        guard let cg = cell as? CGCell else { return cell }
        let name = entries[indexPath.item]
        cg.imageView.image = thumbs.object(forKey: name as NSString)
        cg.spinner.isHidden = cg.imageView.image != nil
        if cg.imageView.image == nil {
            cg.spinner.startAnimating()
            let key = name as NSString
            loadQueue.addOperation { [weak self, weak cg] in
                guard let self = self, let cg = cg else { return }
                // 220 pt on a 3x screen is enough for a grid tile and costs a
                // fraction of a full 1280x720 decode.
                let data = GBEngineBridge.thumbnail(forFile: name, maxPixel: 480)
                let image = data.flatMap { UIImage(data: $0) }
                DispatchQueue.main.async {
                    if let image = image {
                        self.thumbs.setObject(image, forKey: key)
                        cg.imageView.image = image
                    }
                    cg.spinner.stopAnimating()
                    cg.spinner.isHidden = true
                }
            }
        }
        return cg
    }

    func collectionView(_ collectionView: UICollectionView,
                        didSelectItemAt indexPath: IndexPath) {
        collectionView.deselectItem(at: indexPath, animated: true)
        let name = entries[indexPath.item]
        let viewer = CGViewerViewController(name: name, thumb: thumbs.object(forKey: name as NSString))
        navigationController?.pushViewController(viewer, animated: true)
    }
}

private final class CGCell: UICollectionViewCell {
    let imageView = UIImageView()
    let spinner = UIActivityIndicatorView(style: .medium)

    override init(frame: CGRect) {
        super.init(frame: frame)
        contentView.backgroundColor = UIColor.white.withAlphaComponent(0.06)
        contentView.layer.cornerRadius = 8
        contentView.clipsToBounds = true

        imageView.contentMode = .scaleAspectFill
        imageView.clipsToBounds = true
        imageView.translatesAutoresizingMaskIntoConstraints = false
        contentView.addSubview(imageView)
        spinner.color = .white
        spinner.hidesWhenStopped = false
        spinner.translatesAutoresizingMaskIntoConstraints = false
        contentView.addSubview(spinner)

        NSLayoutConstraint.activate([
            imageView.leadingAnchor.constraint(equalTo: contentView.leadingAnchor),
            imageView.trailingAnchor.constraint(equalTo: contentView.trailingAnchor),
            imageView.topAnchor.constraint(equalTo: contentView.topAnchor),
            imageView.bottomAnchor.constraint(equalTo: contentView.bottomAnchor),
            spinner.centerXAnchor.constraint(equalTo: contentView.centerXAnchor),
            spinner.centerYAnchor.constraint(equalTo: contentView.centerYAnchor)
        ])
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }
}

/// Full-size viewer: pinch/double-tap to zoom, tap the close button to leave.
final class CGViewerViewController: UIViewController, UIScrollViewDelegate {

    private let name: String
    private let scroll = UIScrollView()
    private let imageView = UIImageView()

    init(name: String, thumb: UIImage?) {
        self.name = name
        super.init(nibName: nil, bundle: nil)
        imageView.image = thumb
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = .black
        title = (name as NSString).lastPathComponent

        scroll.delegate = self
        scroll.minimumZoomScale = 1
        scroll.maximumZoomScale = 4
        scroll.showsHorizontalScrollIndicator = false
        scroll.showsVerticalScrollIndicator = false
        scroll.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(scroll)

        imageView.contentMode = .scaleAspectFit
        imageView.frame = scroll.bounds
        imageView.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        scroll.addSubview(imageView)

        NSLayoutConstraint.activate([
            scroll.leadingAnchor.constraint(equalTo: view.leadingAnchor),
            scroll.trailingAnchor.constraint(equalTo: view.trailingAnchor),
            scroll.topAnchor.constraint(equalTo: view.topAnchor),
            scroll.bottomAnchor.constraint(equalTo: view.bottomAnchor)
        ])

        let close = UIButton(type: .system)
        close.setImage(UIImage(systemName: "xmark.circle.fill"), for: .normal)
        close.tintColor = .white
        close.backgroundColor = UIColor.black.withAlphaComponent(0.5)
        close.layer.cornerRadius = 18
        close.addTarget(self, action: #selector(closeTapped), for: .touchUpInside)
        close.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(close)
        NSLayoutConstraint.activate([
            close.widthAnchor.constraint(equalToConstant: 36),
            close.heightAnchor.constraint(equalToConstant: 36),
            close.trailingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.trailingAnchor, constant: -12),
            close.topAnchor.constraint(equalTo: view.safeAreaLayoutGuide.topAnchor, constant: 10)
        ])

        let doubleTap = UITapGestureRecognizer(target: self, action: #selector(zoomToggle))
        doubleTap.numberOfTapsRequired = 2
        scroll.addGestureRecognizer(doubleTap)

        loadFull()
    }

    private func loadFull() {
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            guard let self = self else { return }
            let data = GBEngineBridge.data(forFile: self.name)
            let image = data.flatMap { UIImage(data: $0) }
            DispatchQueue.main.async {
                if let image = image {
                    self.imageView.image = image
                    self.scroll.contentSize = image.size
                    self.scroll.setZoomScale(1, animated: false)
                }
            }
        }
    }

    @objc private func closeTapped() {
        navigationController?.popViewController(animated: true)
    }

    @objc private func zoomToggle() {
        let target = scroll.zoomScale > 1.1 ? 1.0 : 2.0
        scroll.setZoomScale(target, animated: true)
    }

    func viewForZooming(in scrollView: UIScrollView) -> UIView? { imageView }
}
