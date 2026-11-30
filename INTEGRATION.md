# Інтеграція в ROM (v9)

Ціль: `libtransaur.so` у `/vendor/lib64/soundfx/`, зареєстрований в `audio_effects.xml`,
керований файлом конфігурації. Аудіообробка для **всіх** застосунків (включно з Netflix),
бо ефект стоїть у ланцюжку мікшера.

## 1. Куди покласти код

Скопіювати репо в дерево, наприклад:

```
external/transaur/            <- вміст цього репо (src/, effect/, Android.bp)
```

`Android.bp` у корені описує модуль `libtransaur` (vendor, `relative_install_path: "soundfx"`).

## 2. Реєстрація ефекту

У `vendor/etc/audio/sku_pineapple/audio_effects.xml` (файл лежить у blob-репо
`proprietary_vendor_lenovo_TB520FU`) додати:

```xml
<!-- у <libraries> -->
<library name="transaur" path="libtransaur.so"/>

<!-- у <effects> -->
<effect name="transaur" library="transaur"
        uuid="7a1f0c2f-9b21-4c33-9a55-1e2b3c4d5e6f"/>
```

> uuid мусить збігатися з `kImpl` у `effect/transaur_effect.c`. Тип (`kType`) —
> `7a1f0c2e-9b21-4c33-9a55-1e2b3c4d5e6f`.

## 3. Збірка

```
PRODUCT_PACKAGES += libtransaur
```

Перевірка без повної прошивки:

```bash
m libtransaur
ls -l out/target/product/lapis/vendor/lib64/soundfx/libtransaur.so
readelf -d out/target/product/lapis/vendor/lib64/soundfx/libtransaur.so | grep NEEDED
```

## 4. Керування

Файл `/data/vendor/transaur.conf` (рядок виду `g=0.60 delay=12 fc=1200 hrir=ms:spreadr`),
перечитується раз на секунду. Хто створює файл — наш eq-app або init-скрипт; контекст SELinux:
`vendor_data_file`, власник `media:audio`, режим `0660`.

Значення: `g` 0…0.9 (0 = вимкнено), `delay` 4…32 семплів, `fc` 200…3000 Гц.
Стартові: `g=0.6 delay=12 fc=1200 hrir=ms:spreadr` — дефолт обраний **власником на слух** на реальній музиці («об'єм додає, до країв вух докидає»).
`hrir` — `ms:spreadr` (дефолт), `ms:spread`/`ms:max` (ширше), `off` (сама крос-канальна мережа), `auto` (суміш ±30°) або напрямок `<азимут>:<висота>`.
Режим `ms:180` **не давати**: звужує сцену (IACC 0.999), власник відкликав.

Режими mid/side (розкладання на простір):
- `ms` — боки одним HRIR на 90° (перекос управо, лишати лише для сумісності);
- `ms:180` — симетрично, але ЗВУЖУЄ базу (виміряно й підтверджено на слух);
- `ms:pair`/`pairr` — симетрична пара ±90° (+ відбиття), звужує реальний матеріал відносно `off`;
- `ms:spread`/`spreadr` — пара + джерела az+30°/az+60° (+ відбиття) — **дефолт**;
- `ms:max` — 4 джерела на бік, найширше, але «більше ефекту».
У всіх: центр (M) іде сухим, простір творить тільки S (інакше HRIR дає піна-провал 7.5 кГц на вокалі).

## 5. Перевірка на пристрої

```bash
adb shell dumpsys media.audio_flinger | grep -i transaur   # ефект у ланцюжку
adb shell dumpsys media.audio_policy  | grep -i transaur   # дескриптор є
# A/B: g=0 -> g=0.6, файл перечитується на ходу, рестарт не потрібен
```

Слуховий критерій: сцена виходить за межі корпусу, низькі стають «ширшими»,
центр не «злипається». Якщо звук став порожнім/дзвінким — зменшити `g` до 0.4.

## 6. Ризики

- `Werror` у дереві: будь-яке попередження зламає збірку — краще зібрати локально
  (`make -C effect check`) до пушу.
- ABI legacy-ефектів стабільний, але сигнатура `create_effect` з `deviceId` — з Android 12+;
  у старіших деревах аргументів менше. Наш ROM — Android 17, сигнатура актуальна.
- Якщо ефект не з'явиться в ланцюжку — перевірити `logcat | grep -i "transaur\|soundfx"`:
  найчастіше це SELinux-контекст файлу бібліотеки або невірний uuid у XML.
