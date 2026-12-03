# Repo hedefleri ve kabul ölçütleri

C++ referans okuyucu ve yazıcı, registry, encoding, dosya depolama ve CLI araçlarının sahibidir.

## 1. Binary çekirdek

Field Registry tipi belirlediğinde kayıtta yalnız ID, LENGTH ve VALUE üretilir. İç içe koleksiyonlarda payload sınırı aşılmadan okuma tamamlanır.

Durum: planlandı.

## 2. Üç profil

Her düzen aynı mantıksal değerle geri okuma testinden geçer. Fixed-width taşması için büyütme veya açık hata kanıtlanır.

Durum: planlandı.

## 3. Depolama ve araçlar

Relocation sonrası referans aynı nesneyi bulur. Converter bilinmeyen alanı korur veya kayıpsız dönüşümün mümkün olmadığını bildirir. CLI bu sonucu çıkış durumuyla iletir.

Durum: planlandı.

## Teslim kaydı

Her aşamanın sonuna kullanılan spec sürümünü, test vaka kimliklerini, sonuç bağlantısını ve açık kalan uyumsuzlukları ekle. Bir sonraki aşama önceki sözleşmeye bağımlıysa bu bağımlılığı PR içinde göster.
