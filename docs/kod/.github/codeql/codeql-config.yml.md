# `.github/codeql/codeql-config.yml`

**Özet:** CodeQL `security-extended` takımından iki sorguyu (`cpp/path-injection`, `cpp/world-writable-file-creation`) gerekçesiyle çıkaran yapılandırma.

- **Katman:** CI
- **Saf mı:** evet (yalnızca veri)
- **Başlık/eş dosya:** `.github/workflows/codeql.yml`

## Ne yapar
`query-filters` ile iki sorguyu dışlar; geri kalan tüm sorgular açık kalır. Sorgu takımı (`security-extended`) iş akışında seçilir, bu dosyada değil.
- `cpp/path-injection`: tek kaynaklar programın kendi komut satırıdır (`--engine ... --exclude <dosya>` ve geliştirici aracı `--ui-preview ... --shot/--out <dosya>`). exe `requireAdministrator` ister; komut satırını seçen zaten yöneticidir. Uygulama bu yolları kullanıcının denetlediği veriden kurmaz.
- `cpp/world-writable-file-creation`: `--ui-preview` aracındaki `fopen(..., "w")` için raporlanır; Windows'ta POSIX kipi, umask ya da 0666 yoktur, yeni dosya klasörün DACL'ini devralır. Uygulamanın kendi oluşturduğu dosyalar `system.c` içindeki tutamaç tabanlı koddan geçer.

## Bağlantılar
- **Kullananlar:** `.github/workflows/codeql.yml` (`config-file`).

## Dikkat
Artık risk: sorgu tümüyle kapalı olduğundan, aynı türden **gerçek** bir sorun (kullanıcının yazabildiği bir yolu açan yeni `fopen`, başkalarının yazabileceği yerde dosya oluşturma) gizlenir. Elle denetim kuralı `CLAUDE.md`'deki "Elevated code must not trust user-writable paths" güvenlik kuralıdır; dosya açan/oluşturan her değişiklik incelemesinde uygulanmalıdır.
