# Teknik dayanaklar

Aşağıdaki bölümler özgün taslaktan alınmıştır. Örnek ID ve byte düzenlerinin durumu merkezi karar kaydında izlenir.

# 5. Universal DDM Type System

DDM'nin standart ve özel veri tipleri için ortak bir Type Registry geliştir.

Type ID'leri veri tipinin anlamını belirtmelidir, fiziksel boyutunu değil.

## 5.1. Type ID grupları

Daha önce belirlenen şu sınıflandırmayı koru:

```text
0x0*  Basic types
0x1*  Dynamic / composite types
0x2*  Additional dynamic types, if required
Sonrası: Custom and extension types
```

Temel tip gruplarının ayrılması zorunludur.

Kesin sayısal ID tahsisleri specification aşamasında doğrulanmalıdır.

Başlangıç için aşağıdaki tabloyu değerlendir:

| Type ID | Name | Description |
|---|---|---|
| 0x00 | NULL | Değersizlik |
| 0x01 | BOOL | Boolean |
| 0x02 | INT | Signed arbitrary-precision integer |
| 0x03 | UINT | Unsigned arbitrary-precision integer |
| 0x04 | FLOAT | Floating-point |
| 0x05 | STRING | Encoded character sequence |
| 0x06 | BYTES | Raw binary |
| 0x07 | DECIMAL | Exact decimal number |
| 0x08 | TIMESTAMP | Temporal instant |
| 0x09 | DURATION | Temporal duration |
| 0x0A–0x0F | RESERVED | Gelecekteki temel tipler |
| 0x10 | RECORD | Field ID tabanlı nesne |
| 0x11 | LIST | Sıralı koleksiyon |
| 0x12 | MAP | Key-value koleksiyonu |
| 0x13 | SET | Benzersiz koleksiyon |
| 0x14 | TUPLE | Pozisyonel bileşik veri |
| 0x15 | REFERENCE | Object reference |
| 0x16 | FUNCTION_REF | Function reference |
| 0x17 | FUNCTION | Function definition |
| 0x18 | TENSOR | Multidimensional data |
| 0x19 | UNION | Alternatif tiplerden biri |
| 0x1A | EXTENSION | Genişletilebilir veri tanımı |

Bu tablo bir başlangıç önerisidir.

Her yeni tip için şu bilgiler belgelenmelidir:

- Mantıksal anlam.
- Geçerli VALUE encoding'leri.
- Minimum ve maksimum geçerli uzunluklar.
- Nullability.
- Canonical representation.
- Equality semantiği.
- Ordering semantiği.
- Hash semantiği.
- Referans veya nested data içerip içermediği.
- Farklı profillerle uyumluluğu.

## 5.2. INT encoding

INT için two's complement binary encoding değerlendirilmeli ve referans specification içerisinde kesin biçimde tanımlanmalıdır.

Önerilen başlangıç byte order little-endian'dır.

```text
Value       LENGTH       Binary

0           1            00
127         1            7F
128         2            80 00
255         2            FF 00
-1          1            FF
-128        1            80
-129        2            7F FF
-256        2            00 FF
```

Dinamik ve canonical encoding'de gereksiz sign-extension byte'ları kaldırılmalıdır.

Fixed-width encoding'de sign extension kullanılarak değer şemada belirlenen fiziksel genişliğe tamamlanmalıdır.

Signed integer karşılaştırması sıradan byte dizisi karşılaştırması üzerinden yapılmamalıdır.

## 5.3. UINT encoding

UINT unsigned binary integer olarak saklanmalıdır.

Örnek:

```text
0       -> 00
255     -> FF
256     -> 00 01
65536   -> 00 00 01
```

18.446.744.073.709.551.616 değeri:

```text
00 00 00 00 00 00 00 00 01
```

Bu değerin LENGTH bilgisi 9 byte'tır.

Canonical encoding'de gereksiz yüksek anlamlı sıfır byte'ları kaldırılmalıdır.

Sıfır değerinin canonical temsili açıkça belirlenmelidir. Başlangıç için 1 byte `00` önerilir.

Negatif bir INT değerinin UINT'e dönüştürülmesi sessizce gerçekleştirilmemelidir.

## 5.4. FLOAT encoding

FLOAT için farklı fiziksel genişlikleri ayrı mantıksal Type ID'leri olarak tanımlama.

Aşağıdaki gibi metadata kullan:

```text
TYPE = FLOAT
ENCODING = IEEE754
BYTE_LENGTH = 4
```

veya:

```text
TYPE = FLOAT
ENCODING = IEEE754
BYTE_LENGTH = 8
```

FLOAT değerlerinin uzunluğu tek başına bütün floating-point semantiğini belirlemek için yeterli olmayabilir.

Şunları açıkça tanımla:

- Exponent ve mantissa düzeni.
- IEEE 754 uyumluluğu.
- NaN.
- Infinity.
- Signed zero.
- Subnormal değerler.
- Precision.
- Rounding policy.
- Canonical NaN policy.
- Alternatif yüksek hassasiyetli floating-point encoding'ler.

FLOAT'un dinamik genişlikli olması her işlemin otomatik ve kayıpsız hassasiyet artışıyla sonuçlanacağı anlamına gelmez. Arithmetic precision policy ayrıca tanımlanmalıdır.

## 5.5. DECIMAL encoding

DECIMAL, özellikle exact decimal arithmetic gereken sistemler için kullanılmalıdır.

Örnek mantıksal temsil:

```text
VALUE = COEFFICIENT × 10^EXPONENT
```

Örneğin:

```text
12.345
COEFFICIENT = 12345
EXPONENT = -3
```

Coefficient ve exponent arbitrary-precision INT kullanabilmelidir.

Şunları belirle:

- Scale.
- Precision.
- Canonical trailing-zero policy.
- Exact equality.
- Representation-preserving equality.
- Rounding mode.
- Overflow ve kaynak sınırları.

DECIMAL ve FLOAT farklı mantıksal tiplerdir.

## 5.6. STRING encoding

STRING için varsayılan metin encoding'i UTF-8 olarak değerlendirilmeli ve specification içerisinde belirlenmelidir.

LENGTH Unicode karakter sayısını değil encoded byte sayısını belirtmelidir.

Örnekler:

```text
Ali       = 3 bytes
YoungLion = 9 bytes
Çağ       = 5 bytes
🦁        = 4 bytes
```

STRING içerisinde `00` byte'ı bulunabilir. Null-terminated string mantığı genel DDM storage sisteminde kullanılmamalıdır.

Geçersiz UTF-8 verileri açıkça reddedilmeli veya specification'da tanımlanmış ayrı bir validation politikası kullanılmalıdır.

Unicode normalization otomatik ve sessiz bir veri değişimine neden olmamalıdır.

STRING equality ve collation kuralları veritabanı katmanında ayrıca tanımlanmalıdır.

## 5.7. NULL, MISSING ve EMPTY

Aşağıdaki durumlar birbirinden farklı olmalıdır:

```text
NULL
MISSING
EMPTY_STRING
EMPTY_LIST
EMPTY_MAP
ZERO
FALSE
```

Örneğin:

```text
NULL               -> TYPE NULL, LEN 0
Empty STRING       -> TYPE STRING, LEN 0
UINT zero          -> TYPE UINT, LEN 1, VALUE 00
```

Schema alanının mevcut olmaması ile mevcut olup NULL değer taşıması birbirinden ayrılmalıdır.

Gerekirse presence bitmap ve validity bitmap birlikte kullanılmalıdır.

---


# 6. Universal DDM File Header

Her DDM dosyası, okuyucunun dosya hakkında önceden bilgi sahibi olmadan formatı tanıyabilmesine olanak veren ortak bir bootstrap header ile başlamalıdır.

Header aşağıdaki bilgileri sağlamalıdır:

```text
Magic
Specification version
Profile ID
Profile version
Feature flags
Root mode
Byte order
ID width
TYPE width
LENGTH width
REFERENCE width
OFFSET width
Header length
Section directory information
Registry descriptors
Required feature information
Optional extensions
```

Her dosyada gereksiz bütün metadata alanlarını zorunlu tutma. Küçük dosyalar için minimal header, gelişmiş dosyalar için genişletilebilir header kullanılabilmelidir.

## 6.1. Bootstrap header

Decoder değişken genişlikli metadata'yı okumadan önce gerekli width bilgilerini öğrenebilmelidir.

Bu nedenle başlangıç header'ının belirli alanları sabit ve önceden tanımlanmış olmalıdır.

Örnek başlangıç taslağı:

```text
Offset  Size  Field

0       4     Magic
4       1     Major version
5       1     Minor version
6       1     Profile ID
7       1     Base flags
8       1     ID_WIDTH
9       1     TYPE_WIDTH
10      1     LENGTH_WIDTH
11      1     REF_WIDTH
12      1     OFFSET_WIDTH
13      1     Root / options
14      2     Header length
```

Toplam başlangıç boyutu: 16 byte.

Örnek:

```text
44 44 4D 00
01 00
01
00
01 01 02 01 02
00
10 00
```

Bu yalnızca taslak bir bootstrap düzenidir. Nihai specification hazırlanırken aşağıdakiler değerlendirilmelidir:

- Genişletilmiş Profile ID desteği.
- Profile version.
- Büyük header desteği.
- Header checksum.
- Required ve optional feature ayrımı.
- Registry offsetleri.
- Section directory offseti.
- Metadata namespace'leri.
- Header extension framing.

16 byte ile sınırlı olmak zorunlu değildir. Ancak gereksiz header overhead'inden kaçın.

## 6.2. Metadata width sistemi

Aşağıdaki genişlikler birbirinden bağımsız olmalıdır:

```text
ID_WIDTH
TYPE_WIDTH
LENGTH_WIDTH
REF_WIDTH
OFFSET_WIDTH
```

Gerektiğinde aşağıdaki ilave width kategorileri tanımlanabilir:

```text
COUNT_WIDTH
SCHEMA_ID_WIDTH
PROFILE_ID_WIDTH
FUNCTION_ID_WIDTH
PAGE_ID_WIDTH
TRANSACTION_ID_WIDTH
SEQUENCE_WIDTH
```

Ancak gereksiz şekilde her metadata kategorisine ayrı bir width ekleme. Ortak width kullanılması anlamlı ve güvenli ise aynı width kullanılabilir.

Metadata genişlikleri 1, 2, 3, 4, 5, 6, 8 ve diğer geçerli byte uzunluklarına sahip olabilir.

Örnek:

```text
ID_WIDTH = 1
TYPE_WIDTH = 1
LENGTH_WIDTH = 3
REF_WIDTH = 5
OFFSET_WIDTH = 6
```

TYPE_WIDTH ile VALUE'nun genişliği birbirine karıştırılmamalıdır.

LENGTH_WIDTH ile gerçek LENGTH de birbirinden bağımsız kavramlardır.

## 6.3. Section-specific metadata

ContainerDDM veya segment tabanlı DDM dosyalarında her section kendi metadata genişliklerine sahip olabilmelidir.

Örnek:

```text
Global Header
    Default ID_WIDTH = 2
    Default LENGTH_WIDTH = 4

Section 01
    Profile = STANDARD
    ID_WIDTH = 1
    LENGTH_WIDTH = 2

Section 02
    Profile = COLUMNAR
    ID_WIDTH = 2
    LENGTH_WIDTH = 3

Section 03
    Profile = BLOB
    OFFSET_WIDTH = 8
    LENGTH_WIDTH = 6
```

Section override, global header'ı geçersiz veya belirsiz hale getirmemelidir.

Metadata inheritance kuralları açık olmalıdır.

---


# 7. Registry System

DDM içerisinde aynı metadata'nın sürekli tekrar edilmesini önlemek için registry sistemi oluştur.

Aşağıdaki registry kategorilerini değerlendir:

```text
Field Registry
Type Registry
Schema Registry
Object Registry
Reference Registry
Function Registry
Dependency Registry
Encoding Registry
Profile Registry
Codec Registry
Resource Registry
```

Küçük ve basit dosyaların bütün registry'leri içermesi zorunlu olmamalıdır.

Sadece kullanılan registry'ler bulunmalıdır.

## 7.1. Field Registry

Field Registry, field ID ile field name ve field type arasında ilişki kurar.

Örnek:

```text
ID  NAME        TYPE

01  name        STRING
02  age         UINT
03  scope       LIST
04  permissions LIST
05  account     RECORD
```

Field Registry ayrıca aşağıdaki opsiyonel metadata'yı taşıyabilmelidir:

```text
Nullable
Optional
Default value
Logical constraints
Child schema reference
Container mode
Common element type
Allowed types
Preferred encoding
Field aliases
Version metadata
```

Her field için bunların tamamı zorunlu tutulmamalıdır.

Field ID ile Field Type ilişkisinin tanımlı olduğu durumlarda body içerisinde TYPE bulunmamalıdır.

Registry scope mekanizması oluştur:

- Dosya genelindeki field registry.
- Section-local registry.
- Schema-local registry.
- Nested record context.
- Registry inheritance ve override.

Örneğin iki farklı record schema'sında ID 01 farklı field'ları ifade edebilir. Bu durum decoder tarafından context üzerinden çözülebilmelidir.

Registry çakışmaları, geçersiz ID'ler ve duplicate field tanımları doğrulanmalıdır.

## 7.2. Type Registry

Custom type'lar kendi mantıksal tanımlarına sahip olmalıdır.

Örnek:

```text
Custom type: Color

Fields:
    red   UINT
    green UINT
    blue  UINT
    alpha UINT
```

Fiziksel genişlik:

```text
red:   1 byte
green: 1 byte
blue:  1 byte
alpha: 1 byte
```

Color değerinin her bileşeni aynı standart UINT tipini kullanır.

Custom type için şunlar tanımlanabilmelidir:

- Stable type identity.
- Type namespace.
- Type version.
- Base representation.
- Schema.
- Constraints.
- Validation.
- Canonical representation.
- Serialization behavior.
- Optional function references.
- Optional dependency metadata.

Custom type ID'lerinin fiziksel genişliği header tarafından desteklenmelidir.

Global built-in ID'ler ile dosya-local custom ID'lerin çakışması engellenmelidir.

## 7.3. Schema Registry

Schema Registry tekrar kullanılan record ve collection yapılarının tanımlanmasını sağlar.

Bir schema aşağıdaki bilgileri içerebilir:

```text
SCHEMA_ID
SCHEMA_VERSION
FIELD_COUNT

For each field:
    FIELD_ID
    LOGICAL_TYPE or FIELD_REGISTRY_REF
    REQUIRED / OPTIONAL
    NULLABLE
    DEFAULT_VALUE
    ENCODING
    WIDTH
    WIDTH_POLICY
    CONSTRAINTS
```

Eğer TYPE zaten Field Registry üzerinden kesin olarak biliniyorsa schema içerisinde tekrar saklanmasına gerek yoktur.

Mantıksal schema ile fiziksel layout schema birbirinden ayrılabilmelidir.

## 7.4. Object ve Reference Registry

Reference sistemi native memory pointer kullanmamalıdır.

Referanslar aşağıdaki yöntemlerle çözülebilir:

- Object ID.
- Section ID + Object ID.
- Page ID + Slot ID.
- Content hash.
- Relative offset.
- External resource identity.

Fiziksel offset ve mantıksal Object ID aynı kavram değildir.

Object relocation işlemi mantıksal referansların bozulmasına neden olmamalıdır.

Dangling reference, invalid reference, duplicate object ID ve cyclic reference durumları ayrı ayrı yönetilmelidir.

---


# 8. StandardDDM root modes

StandardDDM yalnızca key-value record köklerine sahip olmamalıdır.

Daha önce belirlenen üç root mode desteklenmelidir.

## 8.1. Field root

Root yalnızca field'lardan oluşur.

```text
ROOT_MODE = FIELD

BODY:
    FIELD_COUNT

    ID | LENGTH | VALUE
    ID | LENGTH | VALUE
    ID | LENGTH | VALUE
```

TYPE header'dan alınır.

## 8.2. List root

Root doğrudan bir liste olabilir.

```text
ROOT_MODE = LIST

BODY:
    LIST_DESCRIPTOR
    LIST_PAYLOAD
```

Bir liste heterojen veya homojen olabilir.

Heterogeneous list:

```text
TYPE | LENGTH | VALUE
TYPE | LENGTH | VALUE
TYPE | LENGTH | VALUE
```

Homogeneous variable-width list:

```text
COMMON_TYPE
COUNT

LENGTH | VALUE
LENGTH | VALUE
LENGTH | VALUE
```

Homogeneous fixed-width list:

```text
COMMON_TYPE
COMMON_WIDTH
COUNT

VALUE
VALUE
VALUE
```

Ortak descriptor içerisinde bulunan TYPE ve LENGTH tekrar edilmemelidir.

## 8.3. Mixed root

Root hem field hem de liste içeriği taşıyabilmelidir.

```text
ROOT_MODE = MIXED

FIELD_SECTION
LIST_SECTION
```

Her bölüm kendi count, length ve gerekli descriptor bilgisine sahip olmalıdır.

Field ve list item'ların hangi sırada geldiğinin anlamlı olduğu senaryolar için ayrı ordered mixed layout değerlendirilebilir.

Ancak ordered mixed layout kullanılıyorsa field ile list item'ın nasıl ayırt edileceği kesin olarak tanımlanmalıdır.

Decoder tahmin ederek parse yapmamalıdır.

## 8.4. Nested containers

DDM aşağıdaki gibi nested yapıları desteklemelidir:

```text
RECORD
    LIST
        UINT
        STRING
        LIST
            BOOL
            MAP
            TUPLE
        RECORD
            REFERENCE
```

Her nested container kendi sınırlarına ve gerekli type context'ine sahip olmalıdır.

Bir RECORD içindeki field'ın TYPE bilgisi registry'den alınabilir.

Bir LIST içindeki elemanın TYPE bilgisi ortak element descriptor'dan veya heterojen item metadata'sından alınabilir.

Bir MAP içerisinde key type ve value type ayrı ayrı homojen veya heterojen olabilir.

Bir TUPLE içerisinde her pozisyonun tipi schema tarafından belirlenebiliyorsa TYPE tekrarına gerek yoktur.

---


# 9. StandardDDM tam binary örneği

Aşağıdaki binary örneğini temel test vector'larından biri olarak değerlendir.

Mantıksal veri:

```text
name  = "Ali"
age   = 20
scope = "read"
```

Registry:

```text
01 = name,  STRING
02 = age,   UINT
03 = scope, STRING
```

Bu örnekte:

```text
ID_WIDTH = 1
TYPE_WIDTH = 1
LENGTH_WIDTH = 2
REF_WIDTH = 1
OFFSET_WIDTH = 2
BYTE_ORDER = LITTLE_ENDIAN
```

Minimal registry entry düzeni:

```text
FIELD_ID | TYPE_ID | NAME_LENGTH | NAME_BYTES
```

Registry binary:

```text
03 00

01 05 04 00 6E 61 6D 65
02 03 03 00 61 67 65
03 05 05 00 73 63 6F 70 65
```

Registry count dahil boyut 26 byte'tır.

Örnek 16 byte bootstrap header ile birlikte header boyutu:

```text
16 + 26 = 42 bytes
```

Header length:

```text
2A 00
```

Body:

```text
03 00

01 03 00 41 6C 69
02 01 00 14
03 04 00 72 65 61 64
```

Body içerisinde hiçbir field için TYPE tekrar edilmemiştir.

Body boyutu 19 byte'tır.

Toplam minimal örnek dosya boyutu:

```text
42 + 19 = 61 bytes
```

Tam örnek:

```text
44 44 4D 00 01 00 01 00
01 01 02 01 02 00 2A 00

03 00

01 05 04 00 6E 61 6D 65
02 03 03 00 61 67 65
03 05 05 00 73 63 6F 70 65

03 00

01 03 00 41 6C 69
02 01 00 14
03 04 00 72 65 61 64
```

Bu örnek seçilen minimal header ve registry grameri için geçerlidir.

Nihai specification'da header framing değiştirilirse test vector'ları buna göre yeniden oluştur.

---


# 10. Liste encoding sisteminin detayları

LIST mantıksal tipi tek bir Type ID'ye sahip olmalıdır.

Aşağıdaki fiziksel liste düzenleri ayrı birer LIST Type ID'si oluşturmamalıdır:

```text
HETEROGENEOUS
HOMOGENEOUS_VARIABLE
HOMOGENEOUS_FIXED
HOMOGENEOUS_OFFSET
HOMOGENEOUS_BLOCK_ADAPTIVE
SCHEMA_RECORD_SEQUENCE
```

Bunlar LIST layout veya encoding metadata'sıdır.

## 10.1. Heterogeneous list

Mantıksal veri:

```text
[UINT(255), STRING("Ali"), INT(-129)]
```

Item payload:

```text
03 01 00 FF
05 03 00 41 6C 69
02 02 00 7F FF
```

TYPE gerekli çünkü her item farklı bir tipe sahip olabilir.

Container descriptor item count ve heterogeneous mode bilgisini taşımalıdır.

## 10.2. Homogeneous variable-width list

Mantıksal veri:

```text
[255, 256, 65536]
```

Descriptor:

```text
ELEMENT_TYPE = UINT
MODE = HOMOGENEOUS_VARIABLE
COUNT = 3
```

Payload:

```text
01 00 FF
02 00 00 01
03 00 00 00 01
```

TYPE eleman başına tekrarlanmaz.

## 10.3. Homogeneous fixed-width list

Descriptor:

```text
ELEMENT_TYPE = UINT
ELEMENT_WIDTH = 3
COUNT = 3
```

Payload:

```text
FF 00 00
00 01 00
00 00 01
```

Hiçbir item için TYPE veya LENGTH saklanmaz.

## 10.4. Homogeneous offset list

Mantıksal veri:

```text
["Ali", "YoungLion", "Çağ"]
```

Descriptor:

```text
ELEMENT_TYPE = STRING
COUNT = 3
OFFSET_WIDTH = 2
```

Offset table:

```text
00 00
03 00
0C 00
11 00
```

Payload:

```text
41 6C 69
59 6F 75 6E 67 4C 69 6F 6E
C3 87 61 C4 9F
```

Bir elemanın LENGTH değeri:

```text
OFFSET[i + 1] - OFFSET[i]
```

Offset tablosunun N+1 eleman içermesi gerekir.

Empty STRING iki eşit offset ile temsil edilebilir.

NULL için ayrı validity bitmap gerekir.

## 10.5. MAP ve TUPLE optimizasyonları

MAP descriptor aşağıdakileri bağımsız belirleyebilmelidir:

```text
KEY_TYPE_MODE
COMMON_KEY_TYPE
KEY_WIDTH_POLICY

VALUE_TYPE_MODE
COMMON_VALUE_TYPE
VALUE_WIDTH_POLICY
```

Örneğin bütün key'ler STRING, bütün VALUE'lar UINT ise TYPE tekrarına gerek yoktur.

TUPLE için pozisyonların tipleri önceden belirlenebilir:

```text
Position 0: STRING
Position 1: UINT, WIDTH = 3
Position 2: BOOL
```

Bu durumda her eleman için TYPE saklanmaz.

SET için equality, hashing ve uniqueness kuralları specification tarafından tanımlanmalıdır.

---


# 11. DDM Schema System

Schema sistemi veri tipleri ile fiziksel saklama kurallarını birbirinden bağımsız tanımlamalıdır.

Örnek schema:

```yaml
schema_id: 1
version: 1

fields:
  - id: 1
    name: user_id
    type: UINT
    encoding: FIXED_WIDTH
    byte_length: 3
    width_policy: GROW

  - id: 2
    name: age
    type: UINT
    encoding: FIXED_WIDTH
    byte_length: 1

  - id: 3
    name: name
    type: STRING
    encoding: INLINE_LENGTH
    length_width: 2

  - id: 4
    name: balance
    type: INT
    encoding: VARIABLE_WIDTH
```

Schema sisteminde aşağıdaki özellikler bulunmalıdır:

- Required fields.
- Optional fields.
- Nullable fields.
- Default values.
- Logical type constraints.
- Minimum ve maximum values.
- Minimum ve maximum encoded lengths.
- Fixed-width policy.
- Variable-width policy.
- Dynamic growth policy.
- Custom constraints.
- Nested schemas.
- Union types.
- Schema inheritance gerektiğinde.
- Field aliases.
- Field addition.
- Field removal.
- Field renaming.
- Schema migration.
- Schema versioning.
- Backward compatibility.
- Forward compatibility.
- Physical layout migration.

Field ID'leri schema migration sırasında mümkün olduğunca korunmalıdır.

Silinen field ID'nin hemen başka bir mantıksal field için tekrar kullanılması tehlikelidir. ID reuse kuralları açıkça tanımlanmalıdır.

## 11.1. Logical schema ve physical schema

Örneğin:

```text
Logical:
    id = UINT
    name = STRING

Physical Layout Version 1:
    id WIDTH = 2
    name INLINE_LENGTH

Physical Layout Version 2:
    id WIDTH = 3
    name OFFSET_TABLE
```

Mantıksal schema aynı kalabilirken fiziksel layout değişebilir.

Bu nedenle her fiziksel optimizasyon mantıksal schema version'ını değiştirmek zorunda olmamalıdır.

## 11.2. Width overflow policy

Aşağıdaki politikalar desteklenmelidir:

```text
STRICT
VALUE_GROW
BLOCK_GROW
SCHEMA_GROW
OVERFLOW_REF
RELOCATE
NEW_SEGMENT
```

Bir değer mevcut genişliğe sığmadığında decoder veya writer bunu sessizce truncation ile çözmemelidir.

Örneğin 3 byte UINT alanına 16.777.216 yazılması 4 byte gerektirir.

Politikaya göre:

- İşlem açık bir hata ile reddedilebilir.
- Yeni physical schema oluşturulabilir.
- Yeni block oluşturulabilir.
- Record relocate edilebilir.
- Overflow storage kullanılabilir.
- İlgili alan variable-width encoding'e dönüştürülebilir.

Eski kayıtlar kendi layout metadata'larıyla okunabilir kalmalıdır.

---


# 12. Variable-length data storage

STRING, BYTES, dinamik INT, dinamik UINT, nested RECORD, LIST ve diğer değişken uzunluklu değerler için yeniden kullanılabilir encoding yöntemleri geliştir.

## 12.1. Inline Length

```text
LENGTH | VALUE
```

TYPE daha önce belirlenmişse tekrar edilmez.

Avantaj: Basitlik.

Dezavantaj: Offset index olmadan random access için önceki kayıtları taramak gerekebilir.

## 12.2. Offset Table

```text
OFFSET[0]
OFFSET[1]
...
OFFSET[N]

VALUE_PAYLOAD
```

Her VALUE'nun uzunluğu iki offset arasındaki farktır.

Offsetler monoton olmalı ve payload sınırlarını aşmamalıdır.

## 12.3. Width Table

```text
WIDTH[0]
WIDTH[1]
...
WIDTH[N-1]

VALUE_PAYLOAD
```

Uzunluklar payload'dan ayrı tutulur.

Random access için prefix sum, checkpoint veya yardımcı offset index kullanılabilir.

## 12.4. Fixed Capacity

```text
ACTUAL_LENGTH
RESERVED_CAPACITY_BYTES
```

Örnek:

```text
Capacity = 8
Actual length = 3
Value = Ali
```

Binary:

```text
03 00 | 41 6C 69 00 00 00 00 00
```

Padding ile gerçek veri karıştırılmamalıdır.

## 12.5. Dictionary Encoding

Tekrar eden değerler dictionary içerisinde bir kez saklanmalıdır.

```text
00 -> admin
01 -> user
02 -> moderator
```

Payload:

```text
00 01 01 02 01 00 01 01
```

Dictionary entry'nin kendi TYPE ve LENGTH bilgisi context üzerinden belirlenebilir.

Dictionary index width veri tipinin Type ID'si değildir.

## 12.6. Overflow Reference

Belirli kapasiteyi aşan VALUE'lar ayrı overflow block içerisinde saklanabilir.

Inline descriptor, VALUE'nun inline mı yoksa external block reference mı olduğunu açıkça belirtmelidir.

```text
MODE_INLINE
MODE_OVERFLOW_REF
```

Overflow storage özellikle RowPageDDM, KeyValueDDM ve DDM DB için önemlidir.

## 12.7. Chunked Value

Büyük VALUE:

```text
TOTAL_LOGICAL_LENGTH
CHUNK_COUNT
CHUNK_DIRECTORY
CHUNK_PAYLOADS
```

Her chunk bağımsız erişilebilir ve gerekirse bağımsız sıkıştırılabilir olmalıdır.

## 12.8. Small Value Optimization

Küçük VALUE'lar ayrı bir allocation veya external block yerine descriptor içerisinde saklanabilir.

Inline kapasitesi ve gerçek LENGTH açıkça belirtilmelidir.

---


# 13. DDM Encoding Registry

Encoding ID ve Type ID kesinlikle birbirinden ayrılmalıdır.

Aşağıdaki encoding yöntemlerini değerlendir ve yeniden kullanılabilir bir encoding library oluştur:

| Encoding | Amaç |
|---|---|
| RAW | Temel binary temsil |
| FIXED_WIDTH | Sabit element genişliği |
| VARIABLE_WIDTH | Dinamik element genişliği |
| INLINE_LENGTH | VALUE öncesinde LENGTH |
| OFFSET_TABLE | Offset tablosu |
| WIDTH_TABLE | Uzunluk tablosu |
| DICTIONARY | Tekrar eden değerler |
| RLE | Run-length encoding |
| DELTA | Değer farkları |
| DELTA_OF_DELTA | Farkların farkı |
| BITPACK | Bit seviyesinde encoding |
| BITMAP | Presence ve validity |
| SPARSE | Seyrek veri |
| PREFIX | Ortak prefix |
| FRONT_CODING | Sıralı string optimizasyonu |
| ZIGZAG | Signed integer transformation |
| VARINT | Değişken uzunluklu sayı encoding'i |
| BLOCK_ADAPTIVE | Block-specific width |
| FIXED_CAPACITY | Genişlemeye uygun slot |
| OVERFLOW_REF | External value reference |
| CHUNKED | Chunk-based storage |
| SMALL_INLINE | Inline small value |
| TILED | Tile-based storage |
| FRAME_OF_REFERENCE | Common numeric base |
| CANONICAL | Deterministik representation |

Bazıları encoding, bazıları layout stratejisi, bazıları metadata ve transformation tekniğidir.

Nihai registry tasarımında bunları doğru kategorilere ayır.

Encoding kombinasyonları desteklenebilir.

Örneğin:

```text
UINT
    -> FRAME_OF_REFERENCE
    -> BITPACK
    -> COMPRESSION
```

veya:

```text
STRING
    -> DICTIONARY
    -> RLE
    -> COMPRESSION
```

Decode sırası kesin ve doğrulanabilir olmalıdır.

Global Encoding ID'leri ile profile-local encoding ID'leri çakışmamalıdır.

---


# 15. StandardDDM

StandardDDM genel amaçlı ve maksimum esnekliğe sahip DDM mimarisidir.

Temel binary field düzeni:

```text
HEADER:
    Field Registry
    Type Registry, if needed
    Root descriptor

BODY:
    ID | LENGTH | VALUE
    ID | LENGTH | VALUE
    ID | LENGTH | VALUE
```

Field Registry tarafından TYPE belirleniyorsa body içerisinde TYPE saklanmamalıdır.

Field type dynamic veya union ise runtime type discriminator yalnızca gerekli olduğu durumda saklanabilir.

Örneğin:

```text
Field 01 = name, STRING

01 03 00 41 6C 69
```

```text
Field 02 = age, UINT

02 01 00 14
```

StandardDDM'de VALUE genişliği kayıt bazında değişebilir.

Yeni field tanımı gerektiğinde registry güncellenmeli veya registry extension segment oluşturulmalıdır.

StandardDDM'nin aşağıdaki yetenekleri bulunmalıdır:

- Heterogeneous records.
- Nested records.
- Homogeneous lists.
- Heterogeneous lists.
- Maps.
- Sets.
- Tuples.
- Custom types.
- References.
- Optional schema validation.
- Unknown optional field preservation.
- Field lookup.
- Streaming decode.
- Optional index.

StandardDDM bütün mutation işlemlerinde in-place update garantisi vermek zorunda değildir.

Dosya yeniden yazma, segment append veya relocation gibi seçenekler kullanılabilir.

---


# 16. SchemaDDM

SchemaDDM tekrar eden veri yapılarının ortak schema üzerinden saklanmasını sağlar.

Örnek:

```text
Schema 01:
    Field 01: UINT, WIDTH = 3
    Field 02: UINT, WIDTH = 1
    Field 03: STRING, INLINE_LENGTH
```

Record:

```text
00 01 00 | 14 | 03 00 | 41 6C 69
```

Anlamı:

```text
Field 01 = 256
Field 02 = 20
Field 03 = Ali
```

Her record içerisinde Field ID ve TYPE tekrar edilmez.

Sabit alanların LENGTH bilgisi de schema'da bulunduğundan tekrar edilmez.

Değişken alanlar için INLINE_LENGTH, OFFSET_TABLE, FIXED_CAPACITY veya OVERFLOW_REF kullanılabilir.

SchemaDDM farklı record layout'larını destekleyebilmelidir:

- Fixed-width record.
- Variable-width record.
- Fixed prefix + variable tail.
- Offset-indexed record.
- Nullable record.
- Sparse optional record.
- Hybrid dynamic fields.
- Versioned record.

SchemaDDM'nin özellikle fixed prefix + variable tail düzenini değerlendir.

Örnek:

```text
RECORD HEADER
FIXED FIELDS
VARIABLE FIELD DIRECTORY
VARIABLE DATA
```

Sabit alanlar doğrudan offset üzerinden okunabilir.

Değişken alanlar directory üzerinden erişilebilir.

---


# 17. PackedDDM

PackedDDM maksimum binary yoğunluk ve minimum metadata tekrarını hedefler.

## 17.1. Fixed-width sequence

```text
ELEMENT_TYPE = UINT
ELEMENT_WIDTH = 3
COUNT = 4
```

Payload:

```text
0A 00 00
14 00 00
00 01 00
00 00 01
```

Her elementin TYPE ve LENGTH bilgisi ortak descriptor'da bulunur.

Random access:

```text
offset = payload_start + index * element_width
```

## 17.2. Variable-width sequence

```text
ELEMENT_TYPE = UINT
COUNT = 4
```

Payload:

```text
01 00 0A
01 00 14
02 00 00 01
03 00 00 00 01
```

## 17.3. Block-adaptive sequence

Bir koleksiyon birden fazla block'a ayrılır.

```text
BLOCK 0:
    TYPE = UINT
    WIDTH = 1
    COUNT = 1000

BLOCK 1:
    TYPE = UINT
    WIDTH = 2
    COUNT = 1000

BLOCK 2:
    TYPE = UINT
    WIDTH = 3
    COUNT = 1000
```

TYPE bütün collection için ortak metadata'da tutulabiliyorsa block'larda yeniden saklanmamalıdır.

Tek bir büyük VALUE bütün collection'ın fiziksel genişliğini artırmamalıdır.

## 17.4. FixedRecordArray

Aynı fixed-width schema'ya sahip record'lar kesintisiz binary dizi olarak saklanabilmelidir.

```text
RECORD_WIDTH = 12
RECORD_COUNT = N

RECORD_0
RECORD_1
RECORD_2
...
```

Record içindeki field'lar schema offsets üzerinden erişilebilir.

PackedDDM'nin SIMD, cache locality, sequential scanning ve memory mapping optimizasyonlarını araştır.

3 byte veya 5 byte gibi native olmayan genişliklerin güvenli decoding algoritmalarını geliştir.

---


# 26. ImmutableDDM

ImmutableDDM değiştirilemez veri blokları ve snapshot mimarisi sağlamalıdır.

Bir VALUE güncellendiğinde eski VALUE doğrudan değiştirilmez.

```text
ROOT VERSION 1
    REF A
    REF B

ROOT VERSION 2
    REF C
    REF B
```

Değişmeyen block B ortak kullanılabilir.

ImmutableDDM şu özellikleri destekleyebilir:

```text
COPY_ON_WRITE
CONTENT_ADDRESSING
MERKLE_TREE
SNAPSHOTS
DEDUPLICATION
VERSIONED_ROOTS
```

Canonical encoding özellikle önemlidir.

Aynı mantıksal UINT değeri farklı fiziksel genişliklere sahip olabilir.

Mantıksal content hash hesaplanıyorsa bunların aynı canonical representation'a normalize edilmesi gerekir.

Fiziksel byte hash ve mantıksal content hash birbirinden ayrılmalıdır.

Cryptographic hash algorithm ID ve digest length açıkça belirtilmelidir.

Hash tek başına digital signature veya authenticity sağlamaz.

Garbage collection aktif snapshot ve referansları korumalıdır.

---


# 27. DeltaDDM

DeltaDDM yalnızca değişen verileri saklamalıdır.

Örnek:

```text
BASE:
    health = 100
    gold = 255
    name = Ali

DELTA:
    gold = 256
    name = YoungLion
```

Patch operations:

```text
SET
REMOVE
INSERT
REPLACE
ADD
SUBTRACT
MERGE
MOVE
```

Field Registry TYPE bilgisini sağlıyorsa SET operation içerisinde TYPE tekrarlanmamalıdır.

Örnek:

```text
01 02 02 00 00 01
01 03 09 00 59 6F 75 6E 67 4C 69 6F 6E
```

Entry:

```text
OPERATION | FIELD_ID | LENGTH | VALUE
```

DeltaDDM aşağıdaki durumları ayırt etmelidir:

```text
SET NULL
REMOVE FIELD
UNCHANGED
SET EMPTY
```

Patch uygulamasının base identity veya base hash ile doğrulanması gerekir.

Yanlış base üzerine delta uygulanmamalıdır.

Delta chain limits, snapshot generation, conflict detection ve atomic application geliştir.

---


# 28. LazyDDM

LazyDDM verinin ihtiyaç anında yüklenmesi için tasarlanmalıdır.

Aşağıdaki kavramlar ayrılmalıdır:

```text
LAZY_STORAGE
LAZY_COMPUTATION
```

Lazy storage mevcut VALUE'nun diskten gerektiğinde okunmasıdır.

Lazy computation bir VALUE'nun fonksiyon veya expression üzerinden gerektiğinde hesaplanmasıdır.

Örnek descriptor:

```text
FIELD_ID
MODE
LOCATION or FUNCTION_REFERENCE
```

Mode:

```text
INLINE
OFFSET_AND_LENGTH
OBJECT_REFERENCE
COMPUTED_FUNCTION_REFERENCE
CHUNKED_REFERENCE
```

Field type registry'den biliniyorsa descriptor içerisinde tekrar TYPE saklanmamalıdır.

Lazy loading aşağıdaki profillere uygulanabilmelidir:

```text
StandardDDM
SchemaDDM
ColumnarDDM
PackedDDM
GraphDDM
BlobDDM
ContainerDDM
```

LazyDDM dosya açıldığında bütün VALUE'ları RAM'e almak zorunda olmamalıdır.

Memory budget, cache eviction, prefetch ve dependency-aware cache invalidation geliştir.

Computed field'lar açık izin olmadan çalıştırılmamalıdır.

---


# 29. MappedDDM

MappedDDM memory-mapped dosya erişimine uygun binary düzenleri temsil eder.

Dosya içerisine native memory pointer kaydetme.

Bunun yerine:

```text
RELATIVE_OFFSET
LENGTH
ALIGNMENT
```

kullan.

Memory mapping aşağıdaki fiziksel layout'larla uyumlu olmalıdır:

- Fixed-width sequences.
- FixedRecordArray.
- Column blocks.
- Offset-indexed STRING.
- Tensor blocks.
- Immutable objects.
- Read-only pages.

3 byte genişliğindeki integer gibi non-native genişlikler doğrudan native integer pointer'a cast edilmemelidir.

Zero-copy byte access ile zero-copy native typed access aynı şey değildir.

Aşağıdakileri tanımla:

- Mapping lifetime.
- Read-only ve writable mapping.
- File truncation behavior.
- Page alignment.
- Endianness conversion.
- Safe bounds.
- Concurrent file modification.
- Reference invalidation.
- Platform abstraction.
- Buffer ownership.

Compression veya encryption kullanılan block'larda doğrudan typed access mümkün olmayabilir.

Memory mapping bir access policy olarak başka DDM profilleriyle de birleştirilebilmelidir.

---


# 30. BlobDDM

BlobDDM büyük BYTES, STRING veya encoded resource payload'ları için optimize edilmelidir.

Mimari:

```text
BLOB_DESCRIPTOR
CHUNK_DIRECTORY
CHUNK_PAYLOADS
```

Blob descriptor:

```text
LOGICAL_TYPE
TOTAL_LOGICAL_LENGTH
CHUNK_COUNT
CHUNK_SIZE_POLICY
CODEC
CONTENT_METADATA
```

8 byte'lık blob örneği:

```text
DE AD BE EF AA BB CC DD
```

Chunk directory:

```text
00 00 | 03 00
03 00 | 03 00
06 00 | 02 00
```

Payload:

```text
DE AD BE
EF AA BB
CC DD
```

Her chunk:

```text
OFFSET
STORED_LENGTH
LOGICAL_LENGTH
OPTIONAL_CHECKSUM
CODEC_REFERENCE
```

taşıyabilir.

Stored length ile logical length birbirinden ayrılmalıdır.

BlobDDM:

- Streaming read.
- Streaming write.
- Partial read.
- Random access.
- Independent chunk compression.
- Optional authenticated encryption.
- Content hashing.
- Deduplication.
- External resource reference.
- Large file support.

özelliklerini değerlendirmelidir.

---


# 34. ContainerDDM

ContainerDDM bütün DDM mimarilerini bir dosya içerisinde birleştirmelidir.

```text
UNIVERSAL HEADER
SECTION DIRECTORY
REGISTRIES

SECTION 01 -> StandardDDM
SECTION 02 -> SchemaDDM
SECTION 03 -> PackedDDM
SECTION 04 -> ColumnarDDM
SECTION 05 -> BlobDDM
SECTION 06 -> IndexDDM
SECTION 07 -> GraphDDM
SECTION 08 -> JournalDDM
```

Section descriptor aşağıdaki bilgileri içerebilir:

```text
SECTION_ID
PROFILE_ID
PROFILE_VERSION
FLAGS
OFFSET
STORED_LENGTH
LOGICAL_LENGTH
WIDTH_CONFIGURATION
ENCODING_REFERENCE
CODEC_REFERENCE
REGISTRY_REFERENCE
CHECKSUM
```

Küçük section'lar için minimal descriptor kullanılabilmelidir.

Basitleştirilmiş iki section örneği:

```text
SECTION_COUNT:
02 00

DIRECTORY:
01 01 0E 00 06 00
02 03 14 00 08 00
```

Section 01 StandardDDM payload:

```text
01 00
01 01 00 14
```

Boyut 6 byte. Field 01'in UINT olduğu registry'den bilinmektedir.

Section 02 PackedDDM payload:

```text
03
01 00
03 00
01 02 03
```

Boyut 8 byte.

Directory offsetleri container payload başlangıcına göredir.

Container payload toplam boyutu:

```text
2 + 12 + 6 + 8 = 28 bytes
```

ContainerDDM aşağıdaki özellikleri desteklemelidir:

- Independent section access.
- Section-local width configuration.
- Section-local registries.
- Shared registries.
- Cross-section references.
- Section replacement.
- Section append.
- Section compression.
- Section encryption.
- Section checksum.
- Nested containers, güvenli sınırlar dahilinde.
- Unknown optional section skipping.
- Required section validation.
- Lazy access.
- Streaming.
- Footer directory veya front directory seçenekleri.
- Crash-safe root publication.

Cross-section references, section relocation sonrasında bozulmamalıdır.

---


# 36. Metadata ve VALUE overflow yönetimi

DDM içerisinde iki farklı büyüme problemi bulunur.

## 36.1. VALUE width overflow

Örneğin:

```text
UINT WIDTH = 1
VALUE = 255

ADD 1

REQUIRED WIDTH = 2
VALUE = 256
```

Çözüm profile ve width policy'ye göre belirlenmelidir.

## 36.2. Metadata width overflow

Örneğin:

```text
LENGTH_WIDTH = 1
Maximum representable length = 255
```

256 byte STRING saklamak istendiğinde LENGTH_WIDTH yetersiz kalır.

Bu durumda:

- Header migration.
- Section-specific width override.
- New segment.
- Chunking.
- Explicit alternative metadata encoding.

değerlendirilmelidir.

Global header'daki width değerinin sessizce değiştirilmesi yasaktır.

Mevcut binary veriler eski width ile parse edilmeye devam edebilmelidir.

## 36.3. Arithmetic safety

Decoder içerisinde aşağıdaki unsafe yaklaşımı kullanma:

```cpp
if (offset + length > file_size) {
    return ERROR;
}
```

Bunun yerine host tip dönüşümleri doğrulandıktan sonra subtraction-based bounds checking veya checked arithmetic kullan.

```cpp
if (offset > file_size ||
    length > file_size - offset) {
    return ERROR;
}
```

Aşağıdaki bütün işlemler kontrol edilmelidir:

```text
OFFSET + LENGTH
COUNT * WIDTH
HEADER_SIZE + BODY_SIZE
INDEX * STRIDE
SHAPE PRODUCT
ALLOCATION SIZE
DECOMPRESSION SIZE
```

Format arbitrary-precision değerleri destekleyebilir. Ancak decoder sınırsız RAM tahsis etmek zorunda değildir.

Resource limit ve format capacity ayrı kavramlar olmalıdır.

---


# 39. DDM Compression, Encryption ve Integrity

Compression, encryption ve integrity işlemleri mantıksal Type ID'den bağımsız olmalıdır.

Örnek:

```text
TYPE = STRING
ENCODING = DICTIONARY
COMPRESSION = ZSTD
ENCRYPTION = NONE
```

Codec registry oluştur.

Compression için uygun algoritmaları değerlendir:

```text
NONE
LZ4
ZSTD
DEFLATE
```

Bunların tamamı zorunlu runtime dependency olmak zorunda değildir.

Basit DDM Core sıkıştırma olmadan çalışabilmelidir.

Her compressed block:

```text
STORED_LENGTH
LOGICAL_LENGTH
COMPRESSION_CODEC
CODEC_PARAMETERS
```

taşımalıdır.

Encrypted block'lar authenticated encryption kullanmalıdır.

Key management dosya formatından bağımsız güvenlik politikalarına sahip olmalıdır.

Nonce uniqueness ve authentication tag doğrulaması sağlanmalıdır.

Checksum ile cryptographic authentication birbirine karıştırılmamalıdır.

Desteklenebilecek integrity yöntemleri:

```text
CRC32C
Cryptographic hash
Authenticated encryption
Digital signature
Merkle root
```

Checksum yalnızca bozulma tespitinde kullanılabilir; saldırgana karşı authentication garantisi vermez.

---


# 40. Canonical Encoding

DDM aynı mantıksal VALUE'nun deterministik bir representation'a dönüştürülmesini sağlayabilmelidir.

Canonical encoding aşağıdaki alanlarda kullanılır:

```text
Content hash
Deduplication
Unique index
Digital signature
Deterministic serialization
Cross-platform equality
```

Canonical kurallar:

- Minimal integer representation.
- Signed integer sign-extension policy.
- Deterministic field order, order-insensitive record'larda.
- Map key ordering.
- Set element ordering.
- NaN canonicalization policy.
- Signed zero policy.
- DECIMAL trailing-zero policy.
- String normalization policy.
- Registry identity.
- Custom type identity.

Referans içeren cyclic graph'ların canonical hashing işlemi ayrı tasarım gerektirir.

Bütün graph'ların sıradan recursive hash ile güvenli şekilde hash'lenebileceğini varsayma.

Canonical logical hash ile physical binary hash ayrı tutulmalıdır.

---


# 41. DDM Optimizer

DDM Optimizer verinin kullanım amacına göre uygun profile, encoding ve fiziksel width seçebilmelidir.

Analiz edilen özellikler:

```text
Dataset size
Field count
Schema stability
Type distribution
Integer magnitude distribution
String repetition
String length distribution
Null density
Default density
Read/write ratio
Random access requirement
Sequential scan requirement
Available memory
Disk characteristics
Mutation frequency
Reference density
Compression potential
```

Optimization targets:

```text
MINIMUM_SIZE
MAXIMUM_READ_SPEED
MAXIMUM_WRITE_SPEED
LOW_MEMORY
LOW_LATENCY
FAST_RANDOM_ACCESS
FAST_SEQUENTIAL_SCAN
BALANCED
```

Optimizer her zaman aynı profili önermemelidir.

Örneğin:

```text
Repeated structured records:
    SchemaDDM

Large analytical dataset:
    ColumnarDDM

Write-heavy key-value data:
    SortedRunDDM

Large homogeneous numbers:
    PackedDDM

Mostly empty values:
    SparseDDM

Large binary payload:
    BlobDDM
```

Optimizer'ın seçimi deterministic seçenekle tekrarlanabilir olmalıdır.

Optimizer raporu:

```text
Selected profile
Selected encoding
Estimated physical size
Metadata cost
Expected access characteristics
Compatibility restrictions
Conversion warnings
```

içermelidir.

Optimizer veri kaybına neden olan bir dönüşümü varsayılan olarak yapmamalıdır.

Bir profile dönüşümü mümkün değilse açık hata veya kullanıcı tarafından seçilen explicit lossy conversion kullanılmalıdır.

---


# 42. DDM Analyzer, Validator ve Converter

DDM için bağımsız araçlar geliştir.

Analyzer aşağıdaki bilgileri gösterebilmelidir:

```text
File header
Format version
Profile
Root mode
Registry contents
Section list
Physical offsets
Logical values
Metadata size
Payload size
Compression ratio
Type distribution
Schema distribution
Reference graph
```

Validator:

```text
Magic validation
Version validation
Header validation
Width validation
Registry validation
Section bounds
Field consistency
Type validation
Length validation
Schema validation
Reference validation
Checksum validation
Encoding validation
Resource limits
```

gerçekleştirmelidir.

Converter aşağıdaki dönüşümleri değerlendirmelidir:

```text
Standard -> Schema
Schema -> Packed
RowPage -> Columnar
Columnar -> Standard
Packed -> Sparse
Sparse -> Packed
Graph -> Reference-preserving standard representation
Container -> Individual sections
```

Her dönüşüm her veri seti için mümkün olmayabilir.

Dönüşüm işlemleri logical type preservation, references, NULL/MISSING, collection ordering ve custom types açısından doğrulanmalıdır.

---


# 60. Security ve güvenli binary parsing

DDM parser güvenilmeyen dosyaları açabilmelidir.

Aşağıdaki risklere karşı koruma geliştir:

```text
Integer overflow
Buffer overflow
Out-of-bounds read
Out-of-bounds write
Use-after-free
Malformed header
Invalid widths
Corrupt lengths
Invalid offsets
Overlapping sections
Invalid UTF-8
Invalid type IDs
Duplicate registry IDs
Recursive nesting attacks
Cyclic reference attacks
Decompression bombs
Excessive allocation
Hash collision denial of service
Malformed bytecode
Untrusted function execution
```

Her parser allocation öncesinde length ve resource limits kontrolü yapmalıdır.

Bir reference graph'ın döngü içermesi tek başına geçersiz değildir. Ancak traversal ve materialization algoritmaları döngüleri güvenli yönetmelidir.

Varsayılan limits:

```text
Maximum file size
Maximum logical value length
Maximum allocation
Maximum nesting depth
Maximum registry entries
Maximum decoded elements
Maximum decompression ratio
Maximum runtime instructions
Maximum function recursion
```

konfigüre edilebilir olmalıdır.

Limit aşıldığında açık ve yapılandırılmış error döndürülmelidir.

---


# 61. Error model

DDM yapılandırılmış bir hata sistemi kullanmalıdır.

Örnek kategoriler:

```text
INVALID_MAGIC
UNSUPPORTED_VERSION
UNSUPPORTED_PROFILE
UNSUPPORTED_ENCODING
INVALID_HEADER
INVALID_WIDTH
INVALID_LENGTH
TRUNCATED_INPUT
INVALID_OFFSET
TYPE_MISMATCH
SCHEMA_VIOLATION
WIDTH_OVERFLOW
REFERENCE_ERROR
CHECKSUM_MISMATCH
RESOURCE_LIMIT
UNSUPPORTED_FEATURE
EXECUTION_DENIED
TRANSACTION_CONFLICT
DATABASE_CORRUPTION
```

Error metadata mümkün olduğunda şunları içermelidir:

```text
Error code
File offset
Section ID
Field ID
Schema ID
Expected value
Actual value
Context
```

Malformed data nedeniyle undefined behavior oluşmamalıdır.

Parser hataları, recoverable database hataları ve fatal corruption hataları ayrılmalıdır.

---


# 65. CLI araçları

DDM dosyalarının incelenebilmesi için bağımsız CLI oluştur.

Örnek komutlar:

```bash
ddm inspect file.ddm

ddm validate file.ddm

ddm dump file.ddm --hex

ddm dump file.ddm --logical

ddm info file.ddm --sections

ddm analyze file.ddm

ddm optimize input.ddm output.ddm

ddm convert input.ddm output.ddm --profile columnar

ddm extract container.ddm --section 03

ddm benchmark
```

Database CLI:

```bash
ddmdb create database.ddmdb

ddmdb inspect database.ddmdb

ddmdb query database.ddmdb

ddmdb verify database.ddmdb

ddmdb recover database.ddmdb

ddmdb backup database.ddmdb backup.ddm
```

CLI komutları öneridir.

CLI stable exit codes, machine-readable output ve verbose diagnostic mode desteklemelidir.

---
