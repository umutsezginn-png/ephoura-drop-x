# ephoura // DROP X — Transition & Transient Engine

JUCE 8 (C++20 + WebView) tabanlı, macOS (Universal Binary AU + VST3) ve Windows (VST3) için bulutta otomatik derlenen profesyonel geçiş & transient eklentisi.

## Kurulumsuz Bulut Derleme (GitHub Actions) — 4 Adım

Mac'ine Xcode veya CMake kurmadan çalışan VST3 / AU eklentilerini almak için:

1. **GitHub'da Yeni Depo Aç:** [github.com/new](https://github.com/new) adresinden `ephoura-drop-x` adında yeni bir depo oluştur (Private veya Public fark etmez).
2. **Dosyaları Yükle:** Bu `.zip` içindeki tüm dosya ve klasörleri (özellikle gizli `.github/workflows/build.yml` dosyası dahil) deponun ana dizinine yükle / push et.
   - *Not:* Web arayüzünden sürükle-bırak yaparsan tarayıcı gizli `.github` klasörünü atlayabilir. En temiz yol GitHub Desktop veya Terminal üzerinden `git push` yapmaktır; ya da GitHub'da "Add file → Create new file" diyerek `.github/workflows/build.yml` yolunu manuel ekleyebilirsin.
3. **Otomatik Derlemeyi İzle:** Depoda üstteki **Actions** sekmesine tıkla. `Build ephoura DROP X (macOS & Windows)` akışı otomatik başlayacaktır (~5-8 dakika sürer).
4. **Eklentiyi İndir ve DAW'a At:** Derleme yeşile döndüğünde sayfanın altındaki **Artifacts** bölümünden:
   - `ephoura-DROP-X-macOS` paketini indir.
   - `.vst3` dosyasını `~/Library/Audio/Plug-Ins/VST3/` klasörüne,
   - `.component` (AU) dosyasını `~/Library/Audio/Plug-Ins/Components/` klasörüne kopyala.
   - macOS ilk açılışta imzasız uyarısı verirse Terminal'de şu komutu çalıştır:
     ```bash
     xattr -cr ~/Library/Audio/Plug-Ins/VST3/"ephoura DROP X.vst3"
     xattr -cr ~/Library/Audio/Plug-Ins/Components/"ephoura DROP X.component"
     ```
   - Ableton Live / Logic Pro'yu açıp eklenti taramasını yenile.
