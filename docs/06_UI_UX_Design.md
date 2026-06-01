# PodTrainer - Specyfikacja UI/UX (Vue 3 + Tailwind 4 + DaisyUI)

## 1. Motyw Główny i Wytyczne Stylistyczne (Design System)
- **Motyw:** Dark Mode (sportowy, agresywny, wysoki kontrast). Aplikacja wymusza ciemny motyw DaisyUI (np. `data-theme="dark"` lub `synthwave`).
- **Typografia:** Bezszeryfowa, pogrubiona dla nagłówków i liczników (Tailwind klasy: `font-sans`, `font-bold`, `font-black`, `tracking-tight`).
- **Kolorystyka Graczy (Mapowanie na Pody):** Do oznaczania graczy/drużyn na ekranie używamy klas Tailwind, które naśladują fizyczne diody LED:
  - Czerwony: `text-red-500` / `bg-red-500`
  - Niebieski: `text-blue-500` / `bg-blue-500`
  - Zielony: `text-green-500` / `bg-green-500`
  - Żółty: `text-yellow-400` / `bg-yellow-400`

## 2. Architektura Komponentów (Vue Components)
Aplikacja opiera się na komponencie nadrzędnym `App.vue`, który zawiera globalny pasek nawigacji (Navbar) na górze i obszar renderowania routera (`<router-view>`).

### 2.1. Widok: Połączenie i Ustawienia (`SetupView.vue`)
*Cel: Konfiguracja sieci BLE i testowanie hardware'u.*
- **Header:** Zwykły tekst "Połączenie Urządzeń".
- **Główny Kontener:** Użycie DaisyUI `<div class="card bg-base-200 shadow-xl">`.
- **Sekcja Skanowania:** - Przycisk `<button class="btn btn-primary w-full">` "Skanuj Pody".
  - Podczas skanowania wyświetla się spinner `<span class="loading loading-spinner text-primary"></span>`.
- **Sekcja Podłączonego Mastera:** - Jeśli podłączono, wyświetl duży zielony Badge: `<div class="badge badge-success gap-2">Połączono: Master ID 1</div>`.
  - Suwak (Range Slider) z DaisyUI `<input type="range" min="4" max="16" class="range" />` do określenia, ile podów ma brać udział.
  - Przycisk "Testuj Pody (Ping)", który wywołuje w `useBleStore` komendę `0x10`, aby fizyczne pody zaczęły migać.

### 2.2. Widok: Wybór Gry (`DashboardView.vue`)
*Cel: Menu główne pozwalające wybrać scenariusz z pliku `05_Game_Scenarios.md`.*
- **Układ:** Siatka CSS Grid (`grid grid-cols-1 md:grid-cols-2 gap-4`).
- **Kafelki Gier:** Każda gra to karta DaisyUI.
  ```html
  <div class="card w-full bg-base-200 shadow-xl hover:bg-base-300 transition-all cursor-pointer">
    <div class="card-body items-center text-center">
      <h2 class="card-title text-2xl text-primary">Reaction Strike</h2>
      <p class="text-sm opacity-70">Trening szybkości (1 gracz)</p>
      <div class="card-actions justify-end mt-4">
        <button class="btn btn-accent btn-wide">Graj</button>
      </div>
    </div>
  </div>

### 2.3. Widok: Aktywna Gra (`ActiveGameView.vue`)
*Cel: Ekran wyświetlany podczas trwającej sesji. Maksymalne skupienie uwagi użytkownika. Brak rozpraszaczy.*
- **Wymagania Stanu (Store):** Widok ten musi być rygorystycznie podpięty pod useGameStore. Czyta na bieżąco reaktywne zmienne timeLeft, score, playerScores oraz isGameActive.
- **Układ Główny:** Flexbox wyśrodkowany (flex flex-col items-center justify-center min-h-[80vh]).
 - Licznik Czasu (Główny Punkt Skupienia):
    - Ogromny, centralny zegar. Użycie klas: `<div class="text-[8rem] font-black tabular-nums tracking-tighter text-white drop-shadow-md">`. Format MM:SS.
    - Gdy czas schodzi poniżej 10 sekund, zegar powinien pulsować i zmieniać kolor na czerwony (text-error, animacja animate-pulse).
 - Dynamiczna Punktacja:
    - Tryb Singleplayer: Wyświetla jeden główny blok wyników pod czasem, np. `<div class="text-4xl mt-4 font-bold text-success">Wynik: {{ score }}</div>`.
    - Tryb Multiplayer (np. 1v1 Color Clash): Użycie komponentu Stat z DaisyUI podzielonego wizualnie na kolory przypisane do podów:
    ```html
    <div class="stats shadow w-full max-w-md mt-8 border-t-4 border-base-300">
        <div class="stat place-items-center border-r-4 border-red-500 bg-base-200">
            <div class="stat-title text-red-500 font-bold uppercase">Gracz 1</div>
            <div class="stat-value text-5xl text-white">{{ playerScores[1] }}</div>
        </div>
        <div class="stat place-items-center border-r-4 border-blue-500 bg-base-200">
            <div class="stat-title text-blue-500 font-bold uppercase">Gracz 2</div>
            <div class="stat-value text-5xl text-white">{{ playerScores[2] }}</div>
        </div>
    </div>

 - Zarządzanie: Wielki czerwony przycisk "PRZERWIJ GRĘ" przymocowany blisko dołu ekranu (`<button @click="stopGame" class="btn btn-error btn-lg w-full max-w-sm mt-12 rounded-full">ZATRZYMAJ</button>`), który wysyła payload 0x12 do Mastera.

### 2.4. Widok: Podsumowanie (`ResultsView.vue`)
*Cel: Automatyczne przekierowanie na ten ekran po otrzymaniu sygnału GAME OVER (0x20) od Mastera. Rozbudowana analiza wyników z useGameStore.*

 - Animacja Wejściowa: Przyjazny, sportowy nagłówek "Trening Zakończony!" z delikatną animacją wjazdu (animate-fade-in-up).

 - Karty Statystyk (Dashboard Styl): Użycie ułożonych obok siebie statystyk DaisyUI w celu rozebrania na czynniki pierwsze historii z przed chwili:

    - Zdobyte Punkty: `<div class="stat-value text-primary">{{ finalScore }}</div>`

    - Skuteczność (Hit Ratio): Obliczona na podstawie sumy zdarzeń HIT podzielonych przez sumę (HIT + MISS). Renderowana jako kołowy pasek postępu (Radial Progress w DaisyUI) lub duży procent.

    - Średni Czas Reakcji: Obliczany z tablicy logów w Pinia. `<div class="stat-value text-accent">{{ averageReactionTime }} ms</div>`

    - Najszybszy Cios (Best Hit): `<div class="stat-value text-success">{{ minReactionTime }} ms</div>`

    - Sekcja Akcji: Przyciski powrotne ułożone na dole:

    - Przycisk główny (powtarza zeszłą grę z tym samym payloadem): `<button class="btn btn-primary btn-wide mb-4">Graj Ponownie</button>`

    - Przycisk zapasowy: `<button class="btn btn-outline btn-wide">Wróć do Menu</button>`
