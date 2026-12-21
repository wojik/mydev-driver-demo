# mydev – Linux Character Device Driver

Moduł jądra Linux (LKM) implementujący strumieniowe urządzenie znakowe `/dev/mydev` z obsługą operacji `open`, `read`, `write` oraz `release`.

## Funkcjonalności

* **Bufor kołowy FIFO (128 B):** zapisy (`write`) dopisują dane na koniec strumienia, a odczyty (`read`) zdejmują je znak po znaku ze wskaźników `head` / `tail`. Przy pełnym buforze sterownik zwraca błąd `-ENOSPC` (*Brak miejsca na urządzeniu*).
* **Dynamiczna rejestracja i uprawnienia:** przydzielanie numeru Major (`register_chrdev`), automatyczne tworzenie węzła `/dev/mydev` (`class_create` / `device_create`) oraz wymuszenie uprawnień `0666` (`crw-rw-rw-`) z poziomu jądra poprzez callback `mydev_class->devnode`.
* **Bezpieczeństwo i współbieżność:** bezpieczne kopiowanie User Space $\leftrightarrow$ Kernel Space (`copy_from_user`, `copy_to_user`) oraz ochrona sekcji krytycznej za pomocą mechanizmu `mutex_trylock` (zwracającego `-EBUSY` przy konflikcie dostępu).
* **Transformacje w przestrzeni jądra i telemetria:** sterowanie pracą urządzenia poprzez komendy tekstowe wysyłane na `/dev/mydev`:
  * `CMD:NORMAL` – standardowy tryb FIFO bez modyfikacji znaków (domyślny),
  * `CMD:UPPER` – zamiana małych liter na wielkie w locie podczas zapisu,
  * `CMD:ROT13` – szyfrowanie liter alfabetu łacińskiego (ROT13) w locie,
  * `CMD:REVERSE` – odwracanie zapisywanego fragmentu znaków (z zachowaniem znaku `\n` na końcu),
  * `CMD:CLEAR` – wyczyszczenie bufora kołowego,
  * `CMD:STATS` – odczyt raportu ze statystykami pracy sterownika (tryb, stan bufora, łączne bajty RX/TX, liczba operacji W/R oraz ostatni PID).

## Struktura repozytorium

```text
mydev-driver/
├── src/
│   ├── mydev.c             # Kod źródłowy modułu jądra (v2.1)
│   └── Makefile            # Konfiguracja kompilacji Kbuild (z użyciem $(CURDIR))
├── udev/
│   └── 99-mydev.rules      # Opcjonalna reguła udev (MODE="0666")
├── scripts/
│   └── demo.sh             # Interaktywny skrypt prezentacyjny krok po kroku
├── Makefile                # Główny Makefile przekierowujący do src/
├── .gitignore              # Ignorowanie artefaktów kompilacji
└── README.md               # Dokumentacja projektu
```

## Wymagania

* System operacyjny Linux (testowano na jądrze 6.x / 7.0)
* Narzędzia kompilacji oraz nagłówki aktualnego jądra:
  ```bash
  sudo apt update && sudo apt install -y build-essential linux-headers-$(uname -r)
  ```

## Kompilacja i uruchomienie demo

```bash
# 1. Kompilacja modułu (wynik: src/mydev.ko)
make clean && make

# 2. Podgląd logów jądra na żywo (w osobnym terminalu)
sudo dmesg -C && sudo dmesg -wH

# 3. Uruchomienie interaktywnego demo
./scripts/demo.sh
```

## Przykłady użycia ręcznego

```bash
# Załadowanie modułu i weryfikacja uprawnień
sudo insmod src/mydev.ko
ls -l /dev/mydev

# Sklejanie strumienia FIFO i częściowy odczyt
echo -n 'Linux ' > /dev/mydev
echo -n 'Character ' > /dev/mydev
echo 'Device!' > /dev/mydev
head -c 6 /dev/mydev; echo ''
cat /dev/mydev

# Transformacje w locie
echo 'CMD:UPPER' > /dev/mydev
echo 'strumien w jadrze' > /dev/mydev
cat /dev/mydev

echo 'CMD:ROT13' > /dev/mydev
echo 'Tajna wiadomosc' > /dev/mydev
cat /dev/mydev

echo 'CMD:REVERSE' > /dev/mydev
echo 'Inzynieria' > /dev/mydev
cat /dev/mydev

# Test przepełnienia bufora (128 B -> -ENOSPC) i czyszczenie
python3 -c "print('X'*128, end='')" > /dev/mydev
echo 'Za duzo' > /dev/mydev
echo 'CMD:CLEAR' > /dev/mydev

# Statystyki z przestrzeni jądra
echo 'CMD:STATS' > /dev/mydev
cat /dev/mydev

# Wyładowanie modułu i sprzątanie
sudo rmmod mydev
make clean
```
