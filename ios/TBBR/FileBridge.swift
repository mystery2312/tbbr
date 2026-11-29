import Foundation
import UIKit

/// Export iOS : l'éditeur web déclenche un <a download> ; on écrit le fichier
/// dans le dossier temporaire puis on ouvre la feuille de partage iOS
/// (Enregistrer dans Fichiers, AirDrop, mail...). L'import passe par le
/// sélecteur de fichiers natif de WKWebView (<input type=file>).
final class FileBridge {
    func handle(_ body: Any, from presenter: UIViewController) {
        guard let d = body as? [String: Any],
              let name = d["name"] as? String,
              let b64 = d["data"] as? String,
              let data = Data(base64Encoded: b64) else { return }
        let safe = name.replacingOccurrences(of: "/", with: "_")
        let url = FileManager.default.temporaryDirectory.appendingPathComponent(safe)
        do {
            try data.write(to: url, options: .atomic)
            let av = UIActivityViewController(activityItems: [url], applicationActivities: nil)
            if let pop = av.popoverPresentationController {
                pop.sourceView = presenter.view
                pop.sourceRect = CGRect(x: presenter.view.bounds.midX,
                                        y: presenter.view.bounds.midY, width: 0, height: 0)
            }
            presenter.present(av, animated: true)
        } catch {
            // pas de fichier : l'éditeur garde ses données locales
        }
    }
}
