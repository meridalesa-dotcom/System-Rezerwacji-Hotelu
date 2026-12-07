#ifdef _WIN32
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
    #include <commctrl.h>
    #ifdef _MSC_VER
        #pragma comment(lib, "comctl32.lib")
        #pragma comment(lib, "gdi32.lib")
    #endif
#endif

#include <iostream>
#include <vector>
#include <string>
#include <sstream>
#include <fstream>
#include <algorithm>
#include <memory>
#include <limits>
#include <ctime>
#include <cmath>
#include <cstdio>
#include <regex>
#include <set>
#include <iomanip>

using namespace std;

template<class T>
bool readNumber(const string& text, T& value) {
    istringstream input(text);
    return (input >> value) && (input >> ws).eof();
}

// ============================================================================
// 1. STAŁE KONFIGURACYJNE (Zamiast "Magic Numbers" - Slajd 4)
// ============================================================================
namespace HotelConfig {
    constexpr double BALCONY_SURCHARGE = 50.0;
    constexpr double JACUZZI_MULTIPLIER = 0.30;
    constexpr double KITCHEN_MULTIPLIER = 0.20;
    constexpr double HIGH_SEASON_MULTIPLIER = 1.25;     // Lato (Lipiec-Sierpień)
    constexpr double LONG_STAY_DISCOUNT = 0.90;         // >= 7 nocy (-10%)
    constexpr int LONG_STAY_THRESHOLD = 7;
    const string DEFAULT_DB_FILE = "hotel_data.csv";
}

// ============================================================================
// 2. KLASA DATE (Hermetyzacja, const-correctness, kontrola przeszłości - Slajd 3, 4)
// ============================================================================
class Date {
private:
    int d, m, y;

    static bool leap(int Y) {
        return (Y % 4 == 0 && Y % 100 != 0) || (Y % 400 == 0);
    }

    static int dim(int M, int Y) {
        static const int D[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
        if (M < 1 || M > 12) return 0;
        return (M == 2 && leap(Y)) ? 29 : D[M - 1];
    }

public:
    Date(int dd = 1, int mm = 1, int yy = 2026) : d(dd), m(mm), y(yy) {}

    int getDay() const { return d; }
    int getMonth() const { return m; }
    int getYear() const { return y; }

    bool isValid() const {
        return y >= 1900 && y <= 9999 && m >= 1 && m <= 12 && d >= 1 && d <= dim(m, y);
    }

    static Date today() {
        time_t t = time(nullptr);
        #ifdef _MSC_VER
        tm local{};
        tm* now = localtime_s(&local, &t) == 0 ? &local : nullptr;
#else
        tm* now = localtime(&t);
#endif
        if (now) {
            return Date(now->tm_mday, now->tm_mon + 1, now->tm_year + 1900);
        }
        return Date(1, 1, 2026);
    }

    bool isPast() const {
        return *this < today();
    }

    bool operator<(const Date& o) const {
        return y != o.y ? y < o.y : (m != o.m ? m < o.m : d < o.d);
    }
    bool operator==(const Date& o) const {
        return d == o.d && m == o.m && y == o.y;
    }
    bool operator>=(const Date& o) const {
        return !(*this < o);
    }

    int toDays() const {
        int years = y - 1;
        int total = years * 365 + years / 4 - years / 100 + years / 400;
        for (int M = 1; M < m; ++M) total += dim(M, y);
        return total + d;
    }

    Date nextDay() const {
        if (d < dim(m, y)) return Date(d + 1, m, y);
        return m < 12 ? Date(1, m + 1, y) : Date(1, 1, y + 1);
    }

    int nightsUntil(const Date& o) const {
        return o.toDays() - toDays();
    }

    string toString() const {
        ostringstream os;
        if (d < 10) os << '0';
        os << d << '.';
        if (m < 10) os << '0';
        os << m << '.' << y;
        return os.str();
    }

    static bool parse(const string& str, Date& outDate) {
        static const regex format(R"(^\s*([0-9]{1,2})([./-]|\s+)([0-9]{1,2})([./-]|\s+)([0-9]{4})\s*$)");
        smatch match;
        if (regex_match(str, match, format)) {
            Date date(stoi(match[1]), stoi(match[3]), stoi(match[5]));
            if (date.isValid()) {
                outDate = date;
                return true;
            }
        }
        return false;
    }

    friend ostream& operator<<(ostream& os, const Date& dt) {
        os << dt.toString();
        return os;
    }
};

// ============================================================================
// 3. KLASA GUEST (Nowa funkcja: Dane gościa i liczba osób - Slajd 5)
// ============================================================================
class Guest {
private:
    string fullName;
    string phone;
    int partySize;

public:
    Guest(const string& name = "Anonim", int count = 1, const string& ph = "-")
        : fullName(name), phone(ph), partySize(count) {}

    const string& getName() const { return fullName; }
    const string& getPhone() const { return phone; }
    int getPartySize() const { return partySize; }
};

// ============================================================================
// 4. WZORZEC STRATEGY - PRICING POLICY (Sezony i rabaty - Slajd 5)
// ============================================================================
class PricingPolicy {
public:
    virtual ~PricingPolicy() = default;
    virtual double calculateTotal(double pricePerNight, const Date& in, const Date& out) const = 0;
    virtual string policyName() const = 0;
};

class StandardPricingPolicy : public PricingPolicy {
public:
    double calculateTotal(double pricePerNight, const Date& in, const Date& out) const override {
        int nights = in.nightsUntil(out);
        return pricePerNight * nights;
    }
    string policyName() const override { return "Standardowy"; }
};

class SeasonalDiscountPricingPolicy : public PricingPolicy {
public:
    double calculateTotal(double pricePerNight, const Date& in, const Date& out) const override {
        int nights = in.nightsUntil(out);
        double total = pricePerNight * nights;
        for (int year = in.getYear(); year <= out.getYear(); ++year) {
            int summerStart = max(in.toDays(), Date(1, 7, year).toDays());
            int summerEnd = min(out.toDays(), Date(1, 9, year).toDays());
            total += max(0, summerEnd - summerStart) * pricePerNight
                     * (HotelConfig::HIGH_SEASON_MULTIPLIER - 1);
        }
        // Rabat za długi pobyt (>= 7 nocy)
        if (nights >= HotelConfig::LONG_STAY_THRESHOLD) {
            total *= HotelConfig::LONG_STAY_DISCOUNT;
        }
        return total;
    }
    string policyName() const override {
        return "Sezonowy (+25% Lato, -10% od 7 nocy)";
    }
};

// ============================================================================
// 5. HIERARCHIA KLAS ROOM (Jedno źródło ceny pricePerNight(), brak duplikacji desc() - Slajd 3, 4, 5)
// ============================================================================
class Room {
private:
    int id;
    int floor;
    int capacity;
    double basePrice;

public:
    Room(int i, int f, int cap, double price)
        : id(i), floor(f), capacity(cap), basePrice(price) {}
    virtual ~Room() = default;

    int getId() const { return id; }
    int getFloor() const { return floor; }
    int getCapacity() const { return capacity; }
    double getBasePrice() const { return basePrice; }

    virtual string typeName() const = 0;
    virtual string desc() const = 0;

    // Wirtualna metoda pricePerNight() jako jedno spójne źródło ceny za noc (Slajd 3)
    virtual double pricePerNight() const {
        return basePrice;
    }

    virtual double priceFor(int nights) const {
        return pricePerNight() * nights;
    }

    string summaryLine() const {
        ostringstream os;
        os << "[ID:" << id << "] " << desc()
           << " | Piętro: " << floor
           << " | Pojemność: " << capacity << " os."
           << " | Cena: " << fixed << setprecision(2) << pricePerNight() << " PLN/noc";
        return os.str();
    }

    friend ostream& operator<<(ostream& os, const Room& r) {
        // Naprawiono: wypisuje kompletny opis raz, bez powtarzania desc() w listach (Slajd 3)
        os << r.summaryLine();
        return os;
    }
};

class SingleRoom : public Room {
private:
    bool desk;
public:
    SingleRoom(int i, int f, double pr, bool d = true)
        : Room(i, f, 1, pr), desk(d) {}

    string typeName() const override { return "Single"; }
    string desc() const override {
        return string("Pokój 1-os. | Biurko: ") + (desk ? "TAK" : "NIE");
    }
};

class DoubleRoom : public Room {
private:
    string bed;
    bool balcony;
public:
    DoubleRoom(int i, int f, double pr, const string& b = "double", bool bal = false)
        : Room(i, f, 2, pr), bed(b), balcony(bal) {}

    string typeName() const override { return "Double"; }
    string desc() const override {
        return string("Pokój 2-os. | Łóżko: ") + bed + " | Balkon: " + (balcony ? "TAK" : "NIE");
    }
    double pricePerNight() const override {
        return getBasePrice() + (balcony ? HotelConfig::BALCONY_SURCHARGE : 0.0);
    }
};

class Suite : public Room {
private:
    int roomsCount;
    bool jacuzzi;
    bool kitchen;
public:
    Suite(int i, int f, double pr, int rc = 2, bool j = true, bool k = true)
        : Room(i, f, rc * 2, pr), roomsCount(rc), jacuzzi(j), kitchen(k) {}

    string typeName() const override { return "Suite"; }
    string desc() const override {
        return string("Apartament (Suite) | Pokoje: ") + to_string(roomsCount)
               + " | Jacuzzi: " + (jacuzzi ? "TAK" : "NIE")
               + " | Kuchnia: " + (kitchen ? "TAK" : "NIE");
    }
    double pricePerNight() const override {
        double mult = 1.0
                    + (jacuzzi ? HotelConfig::JACUZZI_MULTIPLIER : 0.0)
                    + (kitchen ? HotelConfig::KITCHEN_MULTIPLIER : 0.0);
        return getBasePrice() * mult * roomsCount;
    }
};

// ============================================================================
// 6. KLASA RESERVATION (Hermetyzacja, obsługa klasy Guest i edycji - Slajd 4, 5)
// ============================================================================
class Reservation {
private:
    static long long nextId;
    int id;
    int roomId;
    Guest guest;
    Date in;
    Date out;
    double total;

public:
    Reservation(int rId, const Guest& g, const Date& a, const Date& b, double t)
        : id(static_cast<int>(nextId++)), roomId(rId), guest(g), in(a), out(b), total(t) {}

    Reservation(int explicitId, int rId, const Guest& g, const Date& a, const Date& b, double t)
        : id(explicitId), roomId(rId), guest(g), in(a), out(b), total(t) {
    }

    static bool hasFreeId() { return nextId <= numeric_limits<int>::max(); }
    static void reserveThrough(int id) {
        nextId = max(nextId, static_cast<long long>(id) + 1);
    }

    int getId() const { return id; }
    int getRoomId() const { return roomId; }
    const Guest& getGuest() const { return guest; }
    const Date& getCheckIn() const { return in; }
    const Date& getCheckOut() const { return out; }
    double getTotal() const { return total; }

    void updateDatesAndPrice(const Date& newIn, const Date& newOut, double newTotal) {
        in = newIn;
        out = newOut;
        total = newTotal;
    }

    bool overlaps(const Date& a, const Date& b) const {
        return (a < out) && (in < b);
    }

    string summaryLine() const {
        ostringstream os;
        os << "Rezerwacja #" << id
           << " | Pokój ID: " << roomId
           << " | Gość: " << guest.getName() << " (" << guest.getPartySize() << " os.)"
           << " | " << in << " -> " << out
           << " | Cena: " << fixed << setprecision(2) << total << " PLN";
        return os.str();
    }

    friend ostream& operator<<(ostream& os, const Reservation& r) {
        os << r.summaryLine();
        return os;
    }
};
long long Reservation::nextId = 1;

// ============================================================================
// 7. KLASA HOTEL (Czysta logika biznesowa BEZ cout - Slajd 3, 4, 5)
// ============================================================================
struct ActionResult {
    bool success;
    string message;
};

struct RoomFilter {
    string type = "";        // "", "Single", "Double", "Suite"
    double maxPrice = -1.0;  // -1 = brak limitu
    int floor = -1;          // -1 = dowolne piętro
    int minCapacity = 1;
};

class Hotel {
private:
    vector<unique_ptr<Room>> rooms;
    vector<Reservation> reservations;
    unique_ptr<PricingPolicy> pricingPolicy;

public:
    Hotel() : pricingPolicy(make_unique<SeasonalDiscountPricingPolicy>()) {}

    void setPricingPolicy(unique_ptr<PricingPolicy> policy) {
        if (policy) pricingPolicy = move(policy);
    }

    string getPricingPolicyName() const {
        return pricingPolicy ? pricingPolicy->policyName() : "Standardowy";
    }

    const Room* findRoom(int id) const {
        for (const auto& r : rooms) {
            if (r->getId() == id) return r.get();
        }
        return nullptr;
    }

    // Sprawdzenie unikalności ID w addRoom() (Slajd 3)
    ActionResult addRoom(unique_ptr<Room> rm) {
        if (!rm) return { false, "Błąd: pusty wskaźnik pokoju." };
        if (findRoom(rm->getId()) != nullptr) {
            return { false, "Błąd: Pokój o ID " + to_string(rm->getId()) + " już istnieje!" };
        }
        rooms.push_back(move(rm));
        return { true, "Pokój dodany pomyślnie." };
    }

    // Blokada usunięcia pokoju z aktywnymi rezerwacjami lub opcjonalne kaskadowe anulowanie (Slajd 3)
    ActionResult removeRoom(int id, bool forceCancelReservations = false) {
        const Room* r = findRoom(id);
        if (!r) return { false, "Nie znaleziono pokoju o ID " + to_string(id) + "." };

        int activeResCount = 0;
        for (const auto& res : reservations) {
            if (res.getRoomId() == id) activeResCount++;
        }

        if (activeResCount > 0 && !forceCancelReservations) {
            return { false, "Blokada: Pokój ID " + to_string(id) + " ma aktywne rezerwacje (" + to_string(activeResCount) + "). Anuluj je najpierw!" };
        }

        if (forceCancelReservations && activeResCount > 0) {
            reservations.erase(
                remove_if(reservations.begin(), reservations.end(),
                          [id](const Reservation& res) { return res.getRoomId() == id; }),
                reservations.end());
        }

        rooms.erase(
            remove_if(rooms.begin(), rooms.end(),
                      [id](const unique_ptr<Room>& rm) { return rm->getId() == id; }),
            rooms.end());

        return { true, "Pokój ID " + to_string(id) + " został usunięty." };
    }

    vector<const Room*> getAllRooms() const {
        vector<const Room*> result;
        for (const auto& r : rooms) result.push_back(r.get());
        return result;
    }

    bool isRoomOccupied(int roomId, const Date& in, const Date& out, int ignoreResId = -1) const {
        for (const auto& s : reservations) {
            if (s.getId() == ignoreResId) continue;
            if (s.getRoomId() == roomId && s.overlaps(in, out)) return true;
        }
        return false;
    }

    vector<const Room*> getAvailableRooms(const Date& in, const Date& out, const RoomFilter& filter = {}) const {
        vector<const Room*> result;
        if (!in.isValid() || !out.isValid() || !(in < out)) return result;

        for (const auto& r : rooms) {
            if (!filter.type.empty() && r->typeName() != filter.type) continue;
            if (filter.maxPrice >= 0.0 && calculateStayPrice(*r, in, out) > filter.maxPrice * in.nightsUntil(out)) continue;
            if (filter.floor != -1 && r->getFloor() != filter.floor) continue;
            if (r->getCapacity() < filter.minCapacity) continue;

            if (!isRoomOccupied(r->getId(), in, out)) {
                result.push_back(r.get());
            }
        }
        return result;
    }

    double calculateStayPrice(const Room& room, const Date& in, const Date& out) const {
        if (pricingPolicy) {
            return pricingPolicy->calculateTotal(room.pricePerNight(), in, out);
        }
        return room.priceFor(in.nightsUntil(out));
    }

    // Pełna walidacja dat, pojemności oraz przeszłości w makeReservation() (Slajd 3, 5)
    ActionResult makeReservation(int roomId, const Guest& guest, const Date& in, const Date& out, bool checkPastDates = true) {
        const Room* r = findRoom(roomId);
        if (!r) return { false, "Nie znaleziono pokoju o ID " + to_string(roomId) + "!" };
        if (guest.getName().find_first_not_of(" \t\r\n") == string::npos || guest.getName().find_first_of("\r\n") != string::npos) return { false, "Błąd: Imię i nazwisko gościa nie może być puste!" };
        if (!in.isValid() || !out.isValid()) return { false, "Błąd: Niepoprawna data kalendarzowa!" };
        if (checkPastDates && in.isPast()) return { false, "Błąd: Nie można rezerwować dat z przeszłości (" + in.toString() + ")!" };
        if (!(in < out)) return { false, "Błąd: Data wyjazdu musi być późniejsza niż data przyjazdu!" };
        if (guest.getPartySize() < 1 || guest.getPartySize() > r->getCapacity()) {
            return { false, "Błąd: Liczba gości (" + to_string(guest.getPartySize()) + ") przekracza pojemność pokoju (" + to_string(r->getCapacity()) + " os.)!" };
        }
        if (isRoomOccupied(roomId, in, out)) {
            return { false, "Pokój ID " + to_string(roomId) + " jest już zajęty w terminie " + in.toString() + " -> " + out.toString() + "!" };
        }

        int nights = in.nightsUntil(out);
        double price = calculateStayPrice(*r, in, out);
        if (!Reservation::hasFreeId()) return {false, "Brak wolnych ID."};
        reservations.emplace_back(roomId, guest, in, out, price);

        ostringstream msg;
        msg << "Rezerwacja #" << reservations.back().getId() << " utworzona! Liczba nocy: " << nights
            << " | Cena całkowita: " << fixed << setprecision(2) << price << " PLN";
        return { true, msg.str() };
    }

    // Edycja istniejącej rezerwacji (Slajd 5)
    ActionResult editReservation(int resId, const Date& newIn, const Date& newOut) {
        if (!newIn.isValid() || !newOut.isValid() || newIn.isPast() || !(newIn < newOut)) {
            return { false, "Błąd: Niepoprawne nowe daty rezerwacji." };
        }
        for (auto& res : reservations) {
            if (res.getId() == resId) {
                const Room* r = findRoom(res.getRoomId());
                if (!r) return { false, "Błąd pokoju przypisanego do rezerwacji." };
                if (isRoomOccupied(res.getRoomId(), newIn, newOut, resId)) {
                    return { false, "Termin koliduje z inną rezerwacją tego pokoju!" };
                }
                double newPrice = calculateStayPrice(*r, newIn, newOut);
                res.updateDatesAndPrice(newIn, newOut, newPrice);
                ostringstream msg;
                msg << "Rezerwacja #" << resId << " zaktualizowana. Nowa cena: " << fixed << setprecision(2) << newPrice << " PLN";
                return { true, msg.str() };
            }
        }
        return { false, "Nie znaleziono rezerwacji #" + to_string(resId) + "." };
    }

    ActionResult cancelReservation(int id) {
        auto it = find_if(reservations.begin(), reservations.end(),
                          [id](const Reservation& r) { return r.getId() == id; });
        if (it != reservations.end()) {
            reservations.erase(it);
            return { true, "Rezerwacja #" + to_string(id) + " została anulowana." };
        }
        return { false, "Nie znaleziono rezerwacji o ID #" + to_string(id) + "." };
    }

    vector<Reservation> getSortedReservations() const {
        vector<Reservation> sorted = reservations;
        sort(sorted.begin(), sorted.end(),
             [](const Reservation& a, const Reservation& b) { return a.getCheckIn() < b.getCheckIn(); });
        return sorted;
    }

    // Raport przychodów (Slajd 5)
    double getTotalRevenue() const {
        double sum = 0.0;
        for (const auto& r : reservations) sum += r.getTotal();
        return sum;
    }

    // Zapis i odczyt z pliku CSV (Slajd 5)
    ActionResult saveToFile(const string& filename = HotelConfig::DEFAULT_DB_FILE) const {
        ofstream f(filename);
        if (!f.is_open()) return { false, "Nie udało się otworzyć pliku do zapisu: " + filename };
        for (const auto& r : reservations) {
            const string& name = r.getGuest().getName();
            f << r.getId() << ";"
              << r.getRoomId() << ";";
            if (name.find_first_of(";\"") == string::npos) f << name;
            else f << quoted(name, '"', '"');
            f << ";"
              << r.getGuest().getPartySize() << ";"
              << r.getCheckIn().toString() << ";"
              << r.getCheckOut().toString() << ";"
              << setprecision(numeric_limits<double>::max_digits10) << r.getTotal() << "\n";
        }
        f.close();
        if (!f) return {false, "Blad zapisu CSV."};
        return { true, "Zapisano " + to_string(reservations.size()) + " rezerwacji do pliku " + filename };
    }

    ActionResult loadFromFile(const string& filename = HotelConfig::DEFAULT_DB_FILE) {
        ifstream f(filename);
        if (!f.is_open()) return { false, "Brak pliku bazy danych: " + filename };
        vector<Reservation> loaded;
        set<int> ids;
        string line;
        int count = 0;
        while (getline(f, line)) {
            if (line.empty()) continue;
            istringstream ss(line);
            string sid, sr, name, sp, si, so, st;
            int id, roomId, party;
            double total;
            Date in, out;
            bool fields = getline(ss, sid, ';') && getline(ss, sr, ';');
            if (ss.peek() == '"') {
                ss.get();
                int c;
                while ((c = ss.get()) != EOF) {
                    if (c == '"') {
                        if (ss.peek() != '"') break;
                        ss.get();
                    }
                    name.push_back(static_cast<char>(c));
                }
                fields = fields && c == '"' && ss.get() == ';';
            } else {
                fields = fields && getline(ss, name, ';');
            }
            fields = fields && getline(ss, sp, ';') && getline(ss, si, ';')
                     && getline(ss, so, ';') && getline(ss, st);
            if (!fields || !readNumber(sid, id) || id <= 0
                || !ids.insert(id).second || !readNumber(sr, roomId) || !findRoom(roomId)
                || !readNumber(sp, party) || party < 1 || party > findRoom(roomId)->getCapacity()
                || name.find_first_not_of(" \t") == string::npos || !Date::parse(si, in)
                || !Date::parse(so, out) || !(in < out) || !readNumber(st, total)
                || !isfinite(total) || total < 0
                || any_of(loaded.begin(), loaded.end(), [&](const Reservation& r) {
                    return r.getRoomId() == roomId && r.overlaps(in, out);
                })) return {false, "Niepoprawny rekord CSV: " + to_string(count + 1)};
            loaded.emplace_back(id, roomId, Guest(name, party), in, out, total);
            ++count;
        }
        if (!f.eof() || f.bad()) return {false, "Blad odczytu CSV."};
        if (!ids.empty()) Reservation::reserveThrough(*ids.rbegin());
        reservations.swap(loaded);
        return { true, "Wczytano " + to_string(count) + " rezerwacji z pliku " + filename };
    }
};

// ============================================================================
// 8. KLASA CONSOLE UI (Oddzielenie interfejsu od logiki Hotel + readInt() - Slajd 3, 4)
// ============================================================================
class ConsoleUI {
private:
    Hotel& hotel;

    struct EndOfInput {};
    static string readLine() {
        string line;
        if (!getline(cin, line)) throw EndOfInput{};
        return line;
    }

    static int readInt(const string& prompt, int minVal = numeric_limits<int>::min(), int maxVal = numeric_limits<int>::max()) {
        int value = 0;
        while (true) {
            cout << prompt;
            if (readNumber(readLine(), value) && value >= minVal && value <= maxVal) {

                return value;
            }
            cout << "Błąd wejścia! Wprowadź poprawną liczbę całkowitą.\n";


        }
    }

    static double readDouble(const string& prompt) {
        double value = 0.0;
        while (true) {
            cout << prompt;
            if (readNumber(readLine(), value) && isfinite(value) && (value == -1 || value >= 0)) {

                return value;
            }
            cout << "Błąd wejścia! Wprowadź poprawną kwotę.\n";


        }
    }

    static Date readDate(const string& prompt) {
        while (true) {
            cout << prompt;
            string line = readLine();
            Date dt;
            if (Date::parse(line, dt)) return dt;
            cout << "Niepoprawny format lub data! Wpisz np. 15 07 2026 lub 15.07.2026.\n";
        }
    }

public:
    explicit ConsoleUI(Hotel& h) : hotel(h) {}

    void run() try {
        int choice = -1; // Naprawiono: zainicjalizowana zmienna choice (Slajd 3)
        do {
            cout << "\n================ HOTEL SYSTEM (TRYB KONSOLOWY) ================\n"
                 << "Aktywny cennik: " << hotel.getPricingPolicyName() << "\n"
                 << "1. Wyświetl wszystkie pokoje\n"
                 << "2. Sprawdź dostępne pokoje (z filtrowaniem)\n"
                 << "3. Utwórz rezerwację\n"
                 << "4. Edytuj termin rezerwacji\n"
                 << "5. Anuluj rezerwację\n"
                 << "6. Wyświetl rezerwacje i raport przychodów\n"
                 << "7. Usuń pokój\n"
                 << "8. Zapisz / Wczytaj bazę rezerwacji (CSV)\n"
                 << "0. Wyjście\n";

            choice = readInt("Wybór: ", 0, 8);

            if (choice == 1) {
                cout << "\n===== LISTA WSZYSTKICH POKOI =====\n";
                auto all = hotel.getAllRooms();
                if (all.empty()) cout << "Brak pokoi w hotelu.\n";
                for (const auto* r : all) {
                    cout << *r << "\n"; // Bez podwójnego r->desc()! (Slajd 3)
                }
            }
            else if (choice == 2) {
                Date in = readDate("Data przyjazdu (dd.mm.rrrr lub dd mm rrrr): ");
                Date out = readDate("Data wyjazdu  (dd.mm.rrrr lub dd mm rrrr): ");
                if (!(in < out)) {
                    cout << "Błąd: Data wyjazdu musi być późniejsza niż przyjazdu.\n";
                    continue;
                }
                RoomFilter filter;
                filter.minCapacity = readInt("Minimalna liczba miejsc (1-6): ", 1, 6);
                filter.maxPrice = readDouble("Maksymalna średnia cena za noc (-1 = bez limitu): ");

                auto avail = hotel.getAvailableRooms(in, out, filter);
                cout << "\n===== DOSTĘPNE POKOJE (" << in << " -> " << out << ") =====\n";
                if (avail.empty()) {
                    cout << "Brak dostępnych pokoi spełniających kryteria.\n";
                } else {
                    int nights = in.nightsUntil(out);
                    for (const auto* r : avail) {
                        cout << *r << "\n   -> Cena za " << nights << " nocy (z cennikiem): "
                             << fixed << setprecision(2) << hotel.calculateStayPrice(*r, in, out) << " PLN\n";
                    }
                }
            }
            else if (choice == 3) {
                int id = readInt("ID pokoju: ");
                cout << "Imię i nazwisko gościa: ";
                string guestName = readLine();
                int guestsCount = readInt("Liczba gości: ", 1, 10);
                Date in = readDate("Data przyjazdu (dd.mm.rrrr): ");
                Date out = readDate("Data wyjazdu  (dd.mm.rrrr): ");

                auto res = hotel.makeReservation(id, Guest(guestName, guestsCount), in, out);
                cout << res.message << "\n";
            }
            else if (choice == 4) {
                int resId = readInt("ID rezerwacji do edycji: ");
                Date newIn = readDate("Nowa data przyjazdu (dd.mm.rrrr): ");
                Date newOut = readDate("Nowa data wyjazdu  (dd.mm.rrrr): ");
                cout << hotel.editReservation(resId, newIn, newOut).message << "\n";
            }
            else if (choice == 5) {
                int rid = readInt("ID rezerwacji do anulowania: ");
                cout << hotel.cancelReservation(rid).message << "\n";
            }
            else if (choice == 6) {
                cout << "\n===== LISTA REZERWACJI =====\n";
                auto list = hotel.getSortedReservations();
                if (list.empty()) cout << "Brak aktywnych rezerwacji.\n";
                for (const auto& r : list) cout << r << "\n";
                cout << "---------------------------------------------------------------\n";
                cout << "ŁĄCZNY PRZYCHÓD HOTELU: " << fixed << setprecision(2) << hotel.getTotalRevenue() << " PLN\n";
            }
            else if (choice == 7) {
                int rid = readInt("ID pokoju do usunięcia: ");
                auto res = hotel.removeRoom(rid, false);
                cout << res.message << "\n";
            }
            else if (choice == 8) {
                int sub = readInt("1 - Zapisz do CSV, 2 - Wczytaj z CSV: ", 1, 2);
                if (sub == 1) cout << hotel.saveToFile().message << "\n";
                else cout << hotel.loadFromFile().message << "\n";
            }
        } while (choice != 0);
        cout << "Do widzenia!\n";
    } catch (const EndOfInput&) {
        return;
    }
};

// ============================================================================
// 9. NATYWNE OKNO GUI (WIN32 API) Z KALENDARZEM I RĘCZNYM WPISYWANIEM DAT
// ============================================================================
#if defined(_WIN32) && !defined(CONSOLE_ONLY)

enum GuiControlIds {
    IDC_COMBO_ROOM = 101,
    IDC_EDIT_GUEST = 102,
    IDC_EDIT_PARTY = 103,
    IDC_CAL_IN     = 104,
    IDC_CAL_OUT    = 105,
    IDC_EDIT_IN    = 106,
    IDC_EDIT_OUT   = 107,
    IDC_BTN_SYNC   = 108,
    IDC_COMBO_TYPE = 109,
    IDC_EDIT_MAXP  = 110,
    IDC_BTN_AVAIL  = 111,
    IDC_BTN_BOOK   = 112,
    IDC_BTN_CANCEL = 113,
    IDC_EDIT_CANID = 114,
    IDC_BTN_SAVE   = 115,
    IDC_BTN_LOAD   = 116,
    IDC_LIST_ROOMS = 117,
    IDC_LIST_RES   = 118,
    IDC_LBL_STATUS = 119
};

static Hotel* g_hotel = nullptr;
static HWND hComboRoom, hEditGuest, hEditParty, hCalIn, hCalOut, hEditIn, hEditOut;
static HWND hComboType, hEditMaxP, hEditCancelId, hListRooms, hListRes, hLblStatus;
static HFONT hAppFont = nullptr;
static bool g_updatingDates = false;

wstring utf8ToWide(const string& str) {
    if (str.empty()) return L"";
    int size_needed = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), (int)str.size(), NULL, 0);
    wstring wstrTo(size_needed, 0);
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), (int)str.size(), &wstrTo[0], size_needed);
    return wstrTo;
}

string wideToUtf8(const wstring& wstr) {
    if (wstr.empty()) return "";
    int size_needed = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), (int)wstr.size(), NULL, 0, NULL, NULL);
    string strTo(size_needed, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), (int)wstr.size(), &strTo[0], size_needed, NULL, NULL);
    return strTo;
}

string getWndTextUtf8(HWND hwnd) {
    int len = GetWindowTextLengthW(hwnd);
    if (len <= 0) return "";
    wstring buf(len + 1, L'\0');
    GetWindowTextW(hwnd, &buf[0], len + 1);
    buf.resize(len);
    return wideToUtf8(buf);
}

void setWndTextUtf8(HWND hwnd, const string& text) {
    wstring w = utf8ToWide(text);
    SetWindowTextW(hwnd, w.c_str());
}

Date getDateFromCalendar(HWND hCal) {
    SYSTEMTIME st{};
    MonthCal_GetCurSel(hCal, &st);
    return Date(st.wDay, st.wMonth, st.wYear);
}

void setCalendarFromDate(HWND hCal, const Date& dt) {
    if (!dt.isValid()) return;
    SYSTEMTIME st{};
    st.wYear = (WORD)dt.getYear();
    st.wMonth = (WORD)dt.getMonth();
    st.wDay = (WORD)dt.getDay();
    MonthCal_SetCurSel(hCal, &st);
}

void refreshGuiLists(const vector<const Room*>* customRooms = nullptr) {
    if (!g_hotel) return;

    // 1. Odśwież ComboBox wyboru pokoju
    int prevSel = (int)SendMessageW(hComboRoom, CB_GETCURSEL, 0, 0);
    LRESULT prevId = SendMessageW(hComboRoom, CB_GETITEMDATA, prevSel, 0);
    SendMessageW(hComboRoom, CB_RESETCONTENT, 0, 0);
    auto allRooms = g_hotel->getAllRooms();
    const auto& selectable = customRooms ? *customRooms : allRooms;
    for (const auto* r : selectable) {
        ostringstream os;
        os << r->getId() << " - " << r->typeName() << " (" << fixed << setprecision(0) << r->pricePerNight() << " PLN/noc, max " << r->getCapacity() << " os.)";
        wstring item = utf8ToWide(os.str());
        int idx = (int)SendMessageW(hComboRoom, CB_ADDSTRING, 0, (LPARAM)item.c_str());
        SendMessageW(hComboRoom, CB_SETITEMDATA, idx, (LPARAM)r->getId());
    }
    if (!selectable.empty()) {
        auto selected = find_if(selectable.begin(), selectable.end(),
                                [prevId](const Room* r) { return r->getId() == prevId; });
        SendMessageW(hComboRoom, CB_SETCURSEL,
                     selected == selectable.end() ? 0 : selected - selectable.begin(), 0);
    }

    // 2. Odśwież ListBox pokoi
    SendMessageW(hListRooms, LB_RESETCONTENT, 0, 0);
    const vector<const Room*>& roomsToShow = customRooms ? *customRooms : allRooms;
    Date dIn, dOut;
    bool validDates = Date::parse(getWndTextUtf8(hEditIn), dIn) && Date::parse(getWndTextUtf8(hEditOut), dOut) && (dIn < dOut);

    for (const auto* r : roomsToShow) {
        string line = r->summaryLine();
        if (validDates) {
            int nights = dIn.nightsUntil(dOut);
            double total = g_hotel->calculateStayPrice(*r, dIn, dOut);
            bool occ = g_hotel->isRoomOccupied(r->getId(), dIn, dOut);
            ostringstream extra;
            extra << "  ==> [" << (occ ? "ZAJĘTY" : "WOLNY") << " | " << nights << " nocy: " << fixed << setprecision(2) << total << " PLN]";
            line += extra.str();
        }
        wstring wline = utf8ToWide(line);
        int idx = (int)SendMessageW(hListRooms, LB_ADDSTRING, 0, (LPARAM)wline.c_str());
        SendMessageW(hListRooms, LB_SETITEMDATA, idx, (LPARAM)r->getId());
    }

    // 3. Odśwież ListBox rezerwacji
    SendMessageW(hListRes, LB_RESETCONTENT, 0, 0);
    auto resList = g_hotel->getSortedReservations();
    for (const auto& res : resList) {
        wstring wline = utf8ToWide(res.summaryLine());
        int idx = (int)SendMessageW(hListRes, LB_ADDSTRING, 0, (LPARAM)wline.c_str());
        SendMessageW(hListRes, LB_SETITEMDATA, idx, (LPARAM)res.getId());
    }

    // 4. Aktualizuj pasek statusu i przychód
    ostringstream stat;
    stat << "Pokoi w systemie: " << allRooms.size()
         << "   |   Aktywnych rezerwacji: " << resList.size()
         << "   |   Łączny przychód: " << fixed << setprecision(2) << g_hotel->getTotalRevenue() << " PLN"
         << "   |   Cennik: " << g_hotel->getPricingPolicyName();
    setWndTextUtf8(hLblStatus, stat.str());
}

LRESULT CALLBACK HotelWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        hAppFont = CreateFontW(16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

        auto makeCtrl = [&](LPCWSTR cls, LPCWSTR txt, DWORD style, int x, int y, int w, int h, int id) -> HWND {
            HWND hc = CreateWindowExW(0, cls, txt, WS_CHILD | WS_VISIBLE | style, x, y, w, h, hwnd, (HMENU)(INT_PTR)id, GetModuleHandle(NULL), NULL);
            SendMessageW(hc, WM_SETFONT, (WPARAM)hAppFont, TRUE);
            return hc;
        };

        // Sekcja 1: Kalendarze + Ręczne wpisywanie dat
        makeCtrl(L"BUTTON", L"1. Wybór terminu (Kliknij datę w kalendarzu LUB wpisz ręcznie DD.MM.RRRR)", BS_GROUPBOX, 15, 10, 500, 255, 0);
        makeCtrl(L"STATIC", L"Data przyjazdu (Check-In):", 0, 30, 32, 220, 20, 0);
        makeCtrl(L"STATIC", L"Data wyjazdu (Check-Out):", 0, 270, 32, 220, 20, 0);

        hCalIn  = makeCtrl(MONTHCAL_CLASSW, L"", WS_BORDER | MCS_NOTODAYCIRCLE, 25, 55, 225, 160, IDC_CAL_IN);
        hCalOut = makeCtrl(MONTHCAL_CLASSW, L"", WS_BORDER | MCS_NOTODAYCIRCLE, 265, 55, 225, 160, IDC_CAL_OUT);

        SYSTEMTIME st{};
        GetLocalTime(&st);
        MonthCal_SetCurSel(hCalIn, &st);
        Date dInInit = getDateFromCalendar(hCalIn);
        Date dOutInit = dInInit.nextDay().nextDay().nextDay();
        setCalendarFromDate(hCalOut, dOutInit);

        makeCtrl(L"STATIC", L"Wpisz przyjazd:", 0, 25, 225, 95, 22, 0);
        hEditIn = makeCtrl(L"EDIT", utf8ToWide(dInInit.toString()).c_str(), WS_BORDER | ES_AUTOHSCROLL, 120, 223, 95, 24, IDC_EDIT_IN);

        makeCtrl(L"STATIC", L"Wpisz wyjazd:", 0, 230, 225, 85, 22, 0);
        hEditOut = makeCtrl(L"EDIT", utf8ToWide(dOutInit.toString()).c_str(), WS_BORDER | ES_AUTOHSCROLL, 315, 223, 95, 24, IDC_EDIT_OUT);

        makeCtrl(L"BUTTON", L"Ustaw w kalendarzu", BS_PUSHBUTTON, 415, 222, 90, 26, IDC_BTN_SYNC);

        // Sekcja 2: Formularz Rezerwacji i Filtrów
        makeCtrl(L"BUTTON", L"2. Dane Gościa, Pokój i Akcje Rezerwacji", BS_GROUPBOX, 530, 10, 445, 255, 0);

        makeCtrl(L"STATIC", L"Wybierz pokój:", 0, 545, 38, 110, 20, 0);
        hComboRoom = makeCtrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 665, 35, 290, 200, IDC_COMBO_ROOM);

        makeCtrl(L"STATIC", L"Imię i nazwisko:", 0, 545, 73, 110, 20, 0);
        hEditGuest = makeCtrl(L"EDIT", L"Jan Kowalski", WS_BORDER | ES_AUTOHSCROLL, 665, 70, 290, 24, IDC_EDIT_GUEST);

        makeCtrl(L"STATIC", L"Liczba gości:", 0, 545, 108, 110, 20, 0);
        hEditParty = makeCtrl(L"EDIT", L"2", WS_BORDER | ES_NUMBER, 665, 105, 60, 24, IDC_EDIT_PARTY);

        makeCtrl(L"STATIC", L"Filtr typu:", 0, 740, 108, 65, 20, 0);
        hComboType = makeCtrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST, 810, 105, 145, 150, IDC_COMBO_TYPE);
        SendMessageW(hComboType, CB_ADDSTRING, 0, (LPARAM)L"Wszystkie");
        SendMessageW(hComboType, CB_ADDSTRING, 0, (LPARAM)L"Single");
        SendMessageW(hComboType, CB_ADDSTRING, 0, (LPARAM)L"Double");
        SendMessageW(hComboType, CB_ADDSTRING, 0, (LPARAM)L"Suite");
        SendMessageW(hComboType, CB_SETCURSEL, 0, 0);

        makeCtrl(L"STATIC", L"Maks. średnia/noc:", 0, 545, 143, 110, 20, 0);
        hEditMaxP = makeCtrl(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 665, 140, 80, 24, IDC_EDIT_MAXP);
        makeCtrl(L"STATIC", L"PLN (puste = bez limitu)", 0, 755, 143, 180, 20, 0);

        makeCtrl(L"BUTTON", L"Filtruj dostępne pokoje", BS_PUSHBUTTON, 545, 175, 195, 34, IDC_BTN_AVAIL);
        makeCtrl(L"BUTTON", L"ZAREZERWUJ POKÓJ", BS_DEFPUSHBUTTON, 755, 175, 200, 34, IDC_BTN_BOOK);

        makeCtrl(L"STATIC", L"ID Rezerwacji:", 0, 545, 225, 90, 20, 0);
        hEditCancelId = makeCtrl(L"EDIT", L"1", WS_BORDER | ES_NUMBER, 640, 222, 50, 24, IDC_EDIT_CANID);
        makeCtrl(L"BUTTON", L"Anuluj Rezerwację", BS_PUSHBUTTON, 700, 220, 135, 28, IDC_BTN_CANCEL);
        makeCtrl(L"BUTTON", L"Zapisz CSV", BS_PUSHBUTTON, 845, 220, 110, 28, IDC_BTN_SAVE);

        // Sekcja 3: Lista Pokoi
        makeCtrl(L"STATIC", L"Lista Pokoi (Kliknij pokój na liście, aby wybrać go do rezerwacji):", 0, 15, 275, 650, 20, 0);
        hListRooms = makeCtrl(L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | LBS_NOTIFY, 15, 298, 960, 155, IDC_LIST_ROOMS);

        // Sekcja 4: Lista Rezerwacji
        makeCtrl(L"STATIC", L"Aktywne Rezerwacje (Kliknij rezerwację, aby pobrać jej ID do anulowania):", 0, 15, 460, 650, 20, 0);
        hListRes = makeCtrl(L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | LBS_NOTIFY, 15, 482, 960, 145, IDC_LIST_RES);

        // Pasek statusu
        hLblStatus = makeCtrl(L"STATIC", L"Gotowy.", SS_SUNKEN, 15, 635, 960, 24, IDC_LBL_STATUS);

        refreshGuiLists();
        return 0;
    }

    case WM_NOTIFY: {
        LPNMHDR pm = (LPNMHDR)lParam;
        if (!g_updatingDates && (pm->idFrom == IDC_CAL_IN || pm->idFrom == IDC_CAL_OUT) &&
            (pm->code == MCN_SELCHANGE || pm->code == MCN_SELECT)) {
            g_updatingDates = true;
            if (pm->idFrom == IDC_CAL_IN) {
                setWndTextUtf8(hEditIn, getDateFromCalendar(hCalIn).toString());
            } else {
                setWndTextUtf8(hEditOut, getDateFromCalendar(hCalOut).toString());
            }
            refreshGuiLists();
            g_updatingDates = false;
        }
        break;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);

        // Ręczna zmiana tekstu daty -> synchronizuje kalendarz, gdy wpisano pełną poprawną datę
        if (!g_updatingDates && (id == IDC_EDIT_IN || id == IDC_EDIT_OUT) && code == EN_CHANGE) {
            Date parsed;
            string txt = getWndTextUtf8(id == IDC_EDIT_IN ? hEditIn : hEditOut);
            if (txt.size() >= 8 && Date::parse(txt, parsed)) {
                g_updatingDates = true;
                setCalendarFromDate(id == IDC_EDIT_IN ? hCalIn : hCalOut, parsed);
                refreshGuiLists();
                g_updatingDates = false;
            }
        }
        else if (id == IDC_BTN_SYNC) {
            Date dIn, dOut;
            if (Date::parse(getWndTextUtf8(hEditIn), dIn) && Date::parse(getWndTextUtf8(hEditOut), dOut)) {
                g_updatingDates = true;
                setCalendarFromDate(hCalIn, dIn);
                setCalendarFromDate(hCalOut, dOut);
                refreshGuiLists();
                g_updatingDates = false;
            } else {
                MessageBoxW(hwnd, L"Wpisz poprawną datę w formacie DD.MM.RRRR (np. 15.07.2026)!", L"Błąd formatu daty", MB_ICONWARNING);
            }
        }
        else if (id == IDC_LIST_ROOMS && code == LBN_SELCHANGE) {
            int sel = (int)SendMessageW(hListRooms, LB_GETCURSEL, 0, 0);
            if (sel != LB_ERR) {
                int roomId = (int)SendMessageW(hListRooms, LB_GETITEMDATA, sel, 0);
                int cnt = (int)SendMessageW(hComboRoom, CB_GETCOUNT, 0, 0);
                for (int i = 0; i < cnt; ++i) {
                    if ((int)SendMessageW(hComboRoom, CB_GETITEMDATA, i, 0) == roomId) {
                        SendMessageW(hComboRoom, CB_SETCURSEL, i, 0);
                        break;
                    }
                }
            }
        }
        else if (id == IDC_LIST_RES && code == LBN_SELCHANGE) {
            int sel = (int)SendMessageW(hListRes, LB_GETCURSEL, 0, 0);
            if (sel != LB_ERR) {
                int resId = (int)SendMessageW(hListRes, LB_GETITEMDATA, sel, 0);
                setWndTextUtf8(hEditCancelId, to_string(resId));
            }
        }
        else if (id == IDC_BTN_AVAIL) {
            Date dIn, dOut;
            if (!Date::parse(getWndTextUtf8(hEditIn), dIn) || !Date::parse(getWndTextUtf8(hEditOut), dOut) || !(dIn < dOut)) {
                MessageBoxW(hwnd, L"Upewnij się, że data wyjazdu jest późniejsza niż data przyjazdu!", L"Błąd dat", MB_ICONWARNING);
                break;
            }
            RoomFilter filter;
            string partyStr = getWndTextUtf8(hEditParty);
            if (!readNumber(partyStr, filter.minCapacity) || filter.minCapacity < 1) {
                MessageBoxW(hwnd, L"Wpisz dodatnia liczbe calkowita.", L"Błąd", MB_ICONWARNING);
                break;
            }

            string typeStr = getWndTextUtf8(hComboType);
            if (typeStr != "Wszystkie") filter.type = typeStr;

            string maxPStr = getWndTextUtf8(hEditMaxP);
            if (!maxPStr.empty()) {
                if (!readNumber(maxPStr, filter.maxPrice) || !isfinite(filter.maxPrice) || filter.maxPrice < 0) {
                    MessageBoxW(hwnd, L"Niepoprawna cena.", L"Błąd", MB_ICONWARNING);
                    break;
                }
            }

            auto avail = g_hotel->getAvailableRooms(dIn, dOut, filter);
            refreshGuiLists(&avail);
        }
        else if (id == IDC_BTN_BOOK) {
            int sel = (int)SendMessageW(hComboRoom, CB_GETCURSEL, 0, 0);
            if (sel == CB_ERR) {
                MessageBoxW(hwnd, L"Wybierz pokój z listy!", L"Brak pokoju", MB_ICONWARNING);
                break;
            }
            int roomId = (int)SendMessageW(hComboRoom, CB_GETITEMDATA, sel, 0);
            string guestName = getWndTextUtf8(hEditGuest);
            string partyStr = getWndTextUtf8(hEditParty);
            int partySize = 1;
            if (!readNumber(partyStr, partySize) || partySize < 1) {
                MessageBoxW(hwnd, L"Wpisz dodatnia liczbe calkowita.", L"Błąd", MB_ICONWARNING);
                break;
            }

            Date dIn, dOut;
            if (!Date::parse(getWndTextUtf8(hEditIn), dIn) || !Date::parse(getWndTextUtf8(hEditOut), dOut)) {
                MessageBoxW(hwnd, L"Niepoprawny format daty! Użyj DD.MM.RRRR.", L"Błąd daty", MB_ICONERROR);
                break;
            }

            ActionResult res = g_hotel->makeReservation(roomId, Guest(guestName, partySize), dIn, dOut);
            refreshGuiLists();
            MessageBoxW(hwnd, utf8ToWide(res.message).c_str(),
                        res.success ? L"Sukces rezerwacji" : L"Błąd rezerwacji",
                        res.success ? MB_ICONINFORMATION : MB_ICONERROR);
        }
        else if (id == IDC_BTN_CANCEL) {
            string cidStr = getWndTextUtf8(hEditCancelId);
            if (cidStr.empty()) break;
            int resId = 1;
            if (!readNumber(cidStr, resId) || resId < 1) {
                MessageBoxW(hwnd, L"Wpisz dodatnia liczbe calkowita.", L"Błąd", MB_ICONWARNING);
                break;
            }
            ActionResult res = g_hotel->cancelReservation(resId);
            refreshGuiLists();
            MessageBoxW(hwnd, utf8ToWide(res.message).c_str(), L"Anulowanie rezerwacji",
                        res.success ? MB_ICONINFORMATION : MB_ICONWARNING);
        }
        else if (id == IDC_BTN_SAVE) {
            ActionResult res = g_hotel->saveToFile();
            MessageBoxW(hwnd, utf8ToWide(res.message).c_str(), L"Zapis CSV", MB_ICONINFORMATION);
        }
        break;
    }

    case WM_DESTROY:
        if (hAppFont) DeleteObject(hAppFont);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int runNativeGuiApp(Hotel& hotel) {
    g_hotel = &hotel;

    INITCOMMONCONTROLSEX icex{};
    icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
    icex.dwICC = ICC_DATE_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icex);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = HotelWndProc;
    wc.hInstance = GetModuleHandle(NULL);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"HotelReservationWin32Class";
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(
        0, wc.lpszClassName,
        L"System Rezerwacji Hotelu - C++ Native GUI (Kalendarz + Edycja Ręczna)",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 1005, 710,
        NULL, NULL, wc.hInstance, NULL);

    if (!hwnd) return 1;
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    MSG msg{};
    int status;
    while ((status = GetMessageW(&msg, NULL, 0, 0)) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return status < 0 ? 1 : (int)msg.wParam;
}
#endif

// ============================================================================
// 10. FUNKCJA MAIN (Inicjalizacja danych startowych + Uruchomienie GUI lub Konsoli)
// ============================================================================
int main(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif

    Hotel hotel;
    hotel.addRoom(make_unique<SingleRoom>(101, 1, 150.0, true));
    hotel.addRoom(make_unique<SingleRoom>(102, 1, 140.0, false));
    hotel.addRoom(make_unique<DoubleRoom>(201, 2, 250.0, "twin", true));
    hotel.addRoom(make_unique<DoubleRoom>(202, 2, 230.0, "double", false));
    hotel.addRoom(make_unique<Suite>(301, 3, 500.0, 3, true, true));
    hotel.addRoom(make_unique<Suite>(302, 3, 450.0, 2, false, true));

    // Opcjonalnie wczytaj istniejące rezerwacje z pliku CSV
    if (ifstream(HotelConfig::DEFAULT_DB_FILE)) {
        auto loaded = hotel.loadFromFile();
        if (!loaded.success) {
            cerr << loaded.message << "\n";
            return 1;
        }
    }

#if defined(_WIN32) && !defined(CONSOLE_ONLY)
    bool forceConsole = false;
    for (int i = 1; i < argc; ++i) {
        if (string(argv[i]) == "--console") forceConsole = true;
    }
    if (!forceConsole) {
        return runNativeGuiApp(hotel);
    }
#endif

    ConsoleUI ui(hotel);
    ui.run();
    return 0;
}
