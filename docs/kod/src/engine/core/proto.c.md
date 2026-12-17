# `src/engine/core/proto.c`

**Özet:** İlk istemci yükünü (TLS ClientHello ya da HTTP isteği) inceleyip sunucu adını bulur; ayrıca ağın izin verdiği "sahte ad" listesini yönetir.

- **Katman:** motor çekirdeği (Shroudly, MIT)
- **Saf mı:** evet (Win32 yok), birim testi var
- **Başlık/eş dosya:** `proto.h`

Kaynak: Shroudly projesi (https://github.com/umutxyp/Shroudly), MIT lisansı; dosya başlığında belirtilir, tam metin `THIRD_PARTY_LICENSES.txt` dosyasındadır. Bu dosyada `TurkishDPI:` ile işaretlenmiş bir değişiklik yoktur (işaret araması boş).

## Ne yapar
- `proto_inspect(buf, len, out)`: `buf[0] == 0x16` ise `parse_tls`, değilse `parse_http`. TLS: kayıt başlığı, ClientHello (`buf[5] == 1`), oturum kimliği, şifre takımları, sıkıştırma, uzantılar gezilir; `server_name` (tür 0) uzantısından adın mutlak konumu ve uzunluğu (`host_off`, `host_len`) ile küçük harfli `host` (en çok 255 bayt) çıkar; kayıt toplam uzunluğu `tls_record_total`. HTTP: `http_is_request` ile yöntem saptanır (`GET `, `POST `, `HEAD `, `PUT `, `DELETE `, `OPTIONS `, `PATCH `, `TRACE `), üst bilgi satırlarında `Host:` aranır, `:port` kısmı `host` alanından atılır (köşeli ayraçlı IPv6 hariç).
- `tls_expected_len()`: ilk TLS kaydının beklenen toplam uzunluğu (kayıt gövdesi 1..18432 bayt dışında 0).
- Sahte ad tablosu (`--decoy-name`): en çok `PROTO_DECOY_NAMES` (8) ad; `proto_decoy_name_add` harf/rakam/`-`/`.` ve en az bir nokta, 4..253 bayt, etiket en çok 63; küçük harfe çevirip saklar.
- `proto_decoy_rename()`: gerçek ClientHello/HTTP isteğinin kopyasında adı sıradaki sahte adla değiştirir (her uzunlukta); TLS'te kayıt, el sıkışma, uzantılar ve `server_name` uzunlukları yeniden yazılır (`tls_ext_len_at` yapı tutarlı değilse reddeder). Sonuç `limit` ve `cap` içine sığmazsa sıradaki ad denenir; hiçbiri sığmazsa 0.
- `proto_decoy_fill()`: uzunluğu koruyarak (Linux akış sahtesi için) ad alanını sahte adla ya da önüne rastgele harfli etiket eklenmiş sahte adla doldurur.

## Önemli işlevler ve veriler
- `proto_inspect`, `http_is_request`, `tls_expected_len`, `proto_decoy_name_add`, `proto_decoy_names_reset`, `proto_decoy_name_count`, `proto_decoy_rename`, `proto_decoy_fill`.
- Tablolar statik globaldir (`g_dnames`, `g_dn_count`, `g_dn_next`); iş parçacığı korumasız.

## Bağlantılar
- **Kullandıkları:** standart C.
- **Kullananlar:** `decide.c`, `desync.c` (`proto_inspect`, `proto_decoy_rename`), `engine_args.c` (`proto_decoy_name_add`), `filtercase.c` (`proto_inspect`).
- **Testleri:** `tests/core/test_proto.c`, `tests/pieces_test.c`, `tests/desync_test.c` (build-tests.sh listesinde); fuzz: `tests/fuzz/fuzz_proto.c`.

## Dikkat
- `proto_decoy_fill` bu motorda kullanılmaz (çağrıldığı yer yalnızca test; uygulama tarafı doğrulanmadı).
- Bozuk ya da kısa yüklerde ayrıştırıcılar erken döner; `kind` TLS ise bile `host_off` -1 kalabilir (ad bu parçada yoksa).
