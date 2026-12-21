#!/usr/bin/env bash

DEV="/dev/mydev"
KO="src/mydev.ko"

step() {
    echo ""
    echo "======================================================="
    echo "KROK: $1"
    echo "======================================================="
    read -r -p "Nacisnij [Enter], aby wykonac..."
}

run_cmd() {
    echo "$ $1"
    eval "$1"
}

step "1. Zaladowanie sterownika i sprawdzenie uprawnien (0666)"
run_cmd "sudo insmod $KO"
run_cmd "ls -l $DEV"

step "2. Strumien FIFO: sklejanie zapisow i czesciowy odczyt (head vs cat)"
run_cmd "echo -n 'Linux ' > $DEV"
run_cmd "echo -n 'Character ' > $DEV"
run_cmd "echo 'Device!' > $DEV"
run_cmd "head -c 6 $DEV; echo ''"
run_cmd "cat $DEV"

step "3. Transformacja znakow w locie: UPPERCASE oraz ROT13"
run_cmd "echo 'CMD:UPPER' > $DEV"
run_cmd "echo 'strumien w przestrzeni jadra' > $DEV"
run_cmd "cat $DEV"

run_cmd "echo 'CMD:ROT13' > $DEV"
run_cmd "echo 'Tajna wiadomosc' > $DEV"
run_cmd "cat $DEV"

step "4. Odwracanie strumienia: REVERSE"
run_cmd "echo 'CMD:REVERSE' > $DEV"
run_cmd "echo 'Inzynieria Oprogramowania' > $DEV"
run_cmd "cat $DEV"

step "5. Test przepelnienia bufora kolowego (128 B -> ENOSPC)"
run_cmd "python3 -c \"print('X'*128, end='')\" > $DEV"
run_cmd "echo 'Za duzo danych' > $DEV || true"
run_cmd "echo 'CMD:CLEAR' > $DEV"

step "6. Telemetria z przestrzeni jadra (CMD:STATS)"
run_cmd "echo 'CMD:STATS' > $DEV"
run_cmd "cat $DEV"

step "7. Wyrejestrowanie modulu (rmmod)"
run_cmd "sudo rmmod mydev"
run_cmd "ls -l $DEV || echo 'Urzadzenie /dev/mydev usuniete.'"

echo ""
echo "Demo zakonczone."
