# System Rezerwacji Hotelu

A C++ hotel reservation manager with a native Windows interface and a console mode. Search rooms by capacity and average nightly cost, create or change bookings, and save reservations to a local CSV file. Pricing accounts for summer rates and long stays.

## Build and run

In the x64 Native Tools Command Prompt for Visual Studio, run:

~~~bat
cl /nologo /W4 /EHsc /std:c++17 /utf-8 main.cpp /Fe:hotel.exe user32.lib
hotel.exe
~~~

Use `hotel.exe --console` for the text interface. Use the Save CSV action before exiting to keep bookings. The application reads `hotel_data.csv` from its working directory on startup.
