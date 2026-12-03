# ddm-core

C++ referans okuyucu ve yazıcı, registry, encoding, dosya depolama ve CLI araçlarının sahibidir.

İlk teslim belgelemedir. Uygulama ve test sonuçları henüz yayımlanmadı.

- [Repo hedefleri ve kabul ölçütleri](ROADMAP.md)
- [Teknik dayanaklar](DESIGN.md)
- [Çalışma kuralları](AGENTS.md)
- [Program yol haritası](https://github.com/YoungLionOrganization/ddm-spec/blob/main/ROADMAP-PROGRAM.md)

## C++20 binary katmanı

C++20 derleyicisi ve Make ile yerel testleri çalıştırın.

```sh
make test
```

`ddm/binary.hpp` bellek içindeki bir tampon üzerinde sınır kontrollü
okuma ve yazma sağlar. Ham byte dilimleri ve 1–8 byte little-endian
unsigned değerler desteklenir. Hata durumunda cursor ve çıktı korunur.
Okuyucunun döndürdüğü dilim girdi tamponunu ödünç alır.

İlk uygulama adımı binary primitive’leri kapsar. DDM dosya header’ı,
arbitrary-precision INT/UINT ve profil okuyucuları yol haritasındadır.
