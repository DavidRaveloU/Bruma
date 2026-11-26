# Bruma — Barra flotante

Objetivo: shell flotante para Windows con acabado premium (sin tiling), empezando por la barra superior.
Stack: C++20, Win32, Direct2D, DirectComposition (`IDCompositionSurface`).
Build: CMake + MSVC (Visual Studio 18 2026), x64. Repo: github.com/DavidRaveloU/Bruma

## Definición de "barra terminada"

Nada de esto cuenta como hecho hasta que compila sin warnings, pasa `bruma_tests` y se ve funcionando.

**Izquierda — Workspaces**
- [ ] Leer escritorios reales y cuál está activo
- [ ] Un indicador por escritorio, activo con acento
- [ ] Click para cambiar; teclado `Ctrl+Win+←/→` como camino sin APIs internas
- [ ] Overflow cuando no entran

**Centro — Dynamic Island**
- [ ] Colapsada: reproductor real vía SMTC (título, artista, play/pausa, siguiente)
- [ ] Expandida al click: ventana flotante anclada, no reflow de la barra
- [ ] Animación en DirectComposition (transform/opacidad, no repintado)
- [ ] Widget media completo
- [ ] Widget calendario
- [ ] Tercera columna (contenido a definir: `TBD`)
- [ ] Cerrar con Escape y al perder foco

**Derecha — Sistema**
- [ ] Volumen: click mute, hover slider *(hecho)*
- [ ] Red: glifo con 4 estados reales
- [ ] Red: panel con lista, señal, seguridad
- [ ] Red: conectar guardada, conectar nueva con contraseña, olvidar, desconectar
- [ ] Red: apagar/encender Wi-Fi
- [ ] Red: 802.1X empresarial
- [ ] Power: menú con apagar, reiniciar, hibernar, suspender, cerrar sesión + confirmación
- [x] Centro de control: toggles reales
- [x] Centro de control: notificaciones, No molestar, brillo y selector de salida (ADR 0011)
- [ ] System tray: iconos de terceros con overflow
- [ ] Reloj con formato local correcto

**Transversal**
- [ ] Escalado de texto de accesibilidad
- [ ] Una barra por monitor en multi-monitor
- [ ] Hit targets ≥ 23 epx en todo lo clickeable
- [ ] Sin datos falsos: si algo no se puede leer, se muestra el estado honesto

## Specs

S1. La barra es flotante (S8 la hace reservar su franja en el work area), con márgenes respecto al borde superior y esquinas redondeadas, fondo oscuro translúcido y borde de 1px.
S2. La barra se organiza en grupos tipo pill (contenedores redondeados) separados: cluster izquierdo (launcher, clipboard, dots), media centrado, cluster derecho (reloj, layout de teclado, iconos de sistema, power).
S3. El reloj muestra hora y fecha y se actualiza solo, repintando únicamente cuando el texto cambia.
S4. Un solo color de acento (teal); el resto de los iconos es monocromo gris.
S5. Espaciados en ritmo de 4/8 DIP; sin posiciones centradas a mano.
S6. Render por DirectComposition sobre ventana `WS_EX_NOREDIRECTIONBITMAP` con alfa por píxel (sin `WS_EX_LAYERED`), preparado para animar transforms en el hilo de composición más adelante.
S7. Click derecho sobre la barra cierra la app (herramienta de desarrollo, se quita antes de empaquetar).
S8. La barra reserva su franja superior en el work area con `SHAppBarMessage` (`ABM_NEW` / `ABM_SETPOS`), de modo que una ventana maximizada nunca queda debajo de ella.
S9. Cuando la ventana en primer plano cubre el monitor completo, la barra se oculta; al salir del fullscreen vuelve a mostrarse, siempre por encima de las demás ventanas.
S10. El repo está dividido en librerías estáticas por capa (`core`, `platform`, `gfx`, `ui`, `shell`, `app`) con dependencias en un solo sentido; la geometría es matemática pura cubierta por tests sin GPU; el log escribe en `%LOCALAPPDATA%\Bruma\logs`.
S11. Los breakpoints se derivan de las anchuras reales de los elementos, no se eligen a ojo, y cada elemento tiene su propio punto de caída: media 740, fecha 860, dots 520, clipboard 320, iconos 4→3→2 en 480/320. Un test barre de 320 a 4096 DIP verificando que nada se solape ni se salga.
S12. La barra se mantiene legible sin depender del fondo: el borde tiene contraste 4.6:1 contra el fondo de la barra. El reloj recorta con elipsis (`NO_WRAP` + trimming) en vez de partirse en dos líneas.

S13. Zona izquierda = **workspaces** (escritorios virtuales de Windows): un indicador por escritorio, el activo con el color de acento, click para cambiar de escritorio.
S14. Zona central = **Dynamic Island**: colapsada muestra el reproductor; al hacer click se expande a un panel con más contenido; se colapsa al perder foco o con Escape.
S15. Zona derecha = **controles de sistema** (wifi, sonido, ajustes, etc.), **botón de apagado con menú** (apagar, reiniciar, hibernar, suspender, cerrar sesión), **hora y fecha**, y **system tray**.
S16. El system tray muestra los iconos de notificación de las aplicaciones, con overflow cuando no entran.
S17. La plomería de puntero existe: hover con feedback visual y click con hit-testing de 26 DIP (por encima del mínimo de 23 epx de Microsoft). El icono de volumen refleja el estado real del endpoint y alterna mute al hacer click.
S18. El icono de ajustes **no abre la app de configuración**: abre un **centro de control** flotante con notificaciones y toggles (encender/apagar opciones).
S19. Volumen: el click alterna mute (comportamiento actual), y el **hover** muestra un **slider flotante** para ajustar el nivel. Con el audio silenciado el slider muestra **nivel 0**, no el último nivel; arrastrarlo o clickearlo ajusta y **desilencia**, porque el usuario está pidiendo sonido explícitamente.
S20. El icono de red abre un panel flotante con las redes Wi-Fi disponibles y permite conectarse. El glifo cambia según el estado real: ethernet, wifi, sin conexión, o conectado sin internet.
S21. Todos los paneles flotantes comparten el mismo comportamiento: se abren por hover con retardo, toleran que el puntero viaje del icono al panel sin cerrarse, y se cierran al salir de ambos.
S22. Panel de red **completo**: listar redes con SSID, señal y seguridad; conectar a una red guardada; conectar a una red nueva (SSID + contraseña para WPA2/WPA3, o abierta); olvidar una red; desconectar; apagar y encender el Wi-Fi; glifo y estado del panel actualizados en vivo por los eventos del servicio WLAN.
S23. El panel de red **nunca oculta redes**: muestra todas las disponibles y el alto de la ventana queda fijo, con scroll interno (rueda + barra arrastrable). Prohibido un renglón sintético tipo "N more networks".
S24. El orden de la lista es el de Windows: **conectada primero**, después **señal descendente**, y empate resuelto por SSID para que el orden no baile entre refrescos.
S25. El panel permite **encender y apagar el Wi-Fi** desde la cabecera; con el radio apagado no se listan redes y se muestra "Wi-Fi is off".
S26. Conectar a una red **guardada** desde el panel, con estados reales del sistema: conectando, autenticando, conectada, y fallos distinguidos — contraseña incorrecta, red no disponible, y error genérico. Los estados vienen de las notificaciones ACM del sistema WLAN con su `reason code`, nunca de suposiciones. Las redes sin perfil no se ven clickeables hasta que exista el flujo de contraseña.
S27. Red **nueva**: al hacer click en una red sin perfil se abre un formulario en el panel con el SSID, un campo de contraseña que se muestra como **puntos**, un botón de ojo para revelarla u ocultarla, y botones **Conectar** / **Cancelar**. Enter conecta, Escape cancela. Si la contraseña es incorrecta se ve el estado de fallo y **el perfil recién creado se borra**, para no dejar una red guardada rota. Las redes abiertas no piden contraseña.
S28. **Los paneles se abren con click, no con hover.** Un panel abierto se activa y queda abierto hasta que se hace click fuera o se presiona Escape; click en el icono de un panel abierto lo cierra. El icono de volumen ya **no** silencia: el mute se mueve adentro del panel, junto al slider. Se elimina toda la maquinaria de hover: sin temporizadores de apertura, sin rectángulo puente, sin tolerancia de viaje del puntero.
S29. **La validación de la contraseña ocurre en el formulario.** Si falla, el usuario **se queda ahí** con el texto que escribió, el motivo visible adentro del formulario, y el contenido seleccionado para reemplazarlo. Solo se vuelve a la lista cuando la conexión se logra. Nunca se le hace buscar la red otra vez.
S30. **Una conexión fallida nunca puede reportarse como conectada.** El estado `Connected` solo se acepta si la notificación corresponde al SSID del intento en curso y el sondeo posterior confirma la interfaz conectada; tras borrar un perfil creado por el formulario, cualquier `connection_complete` tardío de ese SSID se ignora.
S31. **El micrófono silenciado se dibuja como micrófono**: mismo glifo en rojo con una diagonal encima. Nunca el glifo de altavoz, que significa otra cosa.
S32. **El glifo de altavoz con cruz representa volumen cero o silencio real**: se usa cuando el endpoint está muteado o cuando el nivel maestro es 0.
S33. **Bluetooth, panel completo y profesional.** Alcance de la v1, explícito: encendido/apagado del radio; lista de dispositivos **emparejados** con su estado real de conexión; emparejar un dispositivo nuevo con progreso y errores visibles; quitar un emparejamiento. Fuera de la v1 y delegado explícitamente a la página de Windows: perfiles de servicio avanzados, códecs, y emparejamiento que requiera interacción del dispositivo. Nada de listas falsas ni botones inertes.

S34. **La lista incluye Bluetooth LE, y el escaneo no congela la barra.** Un dispositivo LE (un control Xbox, por ejemplo) es un dispositivo emparejado como cualquier otro: la lista y el escaneo consultan **las dos familias** (`BluetoothDevice` para clásico, `BluetoothLEDevice` para LE), porque ningún selector devuelve la otra. Un dispositivo con enlace vivo cuenta como emparejado (`IsPaired` de Windows contesta `false` para el control estando conectado). Un dispositivo de modo dual, enumerado dos veces, es **una** fila: la identidad es la dirección, no el id. El escaneo nunca ofrece lo que la lista ya muestra. Y como una investigación de Bluetooth tarda ~30 s por familia (medido), corre en un hilo trabajador: la barra sigue respondiendo y el panel muestra "Searching for devices." con su spinner hasta que llega el resultado.

## Tasks

| ID | Spec | Route | Status | Evidence |
|----|------|-------|--------|----------|
| T1 | S1,S6 | inline | done | cmake build OK |
| T2 | S2,S4,S5 | inline | done | cmake build OK |
| T3 | S3 | inline | done | cmake build OK |
| T4 | S7 | inline | done | cmake build OK |
| T5 | S8 | inline | done | work area 0,50 1920x982 tras ABM_SETPOS |
| T6 | S9 | inline | done | barra oculta con ventana fullscreen y restaurada al cerrarla |
| T7 | S10 | inline | done | 6 targets + presets; `cmake --preset` + build limpio |
| T8 | S10 | inline | done | `bruma_tests`: 24 checks, 0 failures |
| T9 | S11 | inline | done | `bruma_tests`: 12.049 checks, 0 failures |
| T10 | S12 | inline | done | borde 4.6:1, reloj con trimming |
| T11 | S13 | inline | done | escritorios virtuales: un punto por escritorio (máx. 9; ninguno si hay uno solo), el activo en acento, resalte al pasar el ratón; clic salta directo al escritorio sin pasar por los intermedios. Lista y activo se leen del registro de Explorer (`core::DesktopsFromRegistry`); el salto activa una ventana propia invisible movida al escritorio destino (`IVirtualDesktopManager`, documentado), con el atajo Win+Ctrl+flecha como respaldo. La interfaz interna (`IVirtualDesktopManagerInternal`) se probó y se descartó: hizo caer Bruma en esta build |
| T12 | S15 | inline | pending | menú de apagado + privilegio SeShutdownPrivilege |
| T13 | S15 | inline | pending | toggles reales: WlanAPI, Core Audio, Radios |
| T14 | S14 | inline | pending | isla: máquina de estados colapsada/expandida + animación. Dividida en T49 (colapsada real), T50 (expandida con animación) y T51 (portapapeles dentro) |
| T15 | S16 | inline | pending | depende de la decisión sobre Shell_TrayWnd |
| T16 | S11,S13,S16 | inline | done | layout por zona (izquierda): avatar, nombre de la app y puntos de escritorio; el nombre se recorta o desaparece antes que los puntos; el portapapeles sale de la barra y pasa a la isla (pendiente) |
| T17 | S17 | inline | done | click real alterna mute; captura antes/después |
| T18 | S19,S21 | delegated | done | panel visible bajo el icono con el nivel real; build limpio, 12.062 checks |
| T19 | S20 | inline | done | glifo ethernet/wifi/offline/sin internet; verificado en pantalla |
| T20 | S22 | inline | pending | `NetworkState` + `WlanRegisterNotification` (una sola fuente de verdad) |
| T21 | S22 | delegated | done | panel con 6 filas, barras de señal, candado y overflow; 8 redes reales |
| T22 | S22 | inline | pending | conectar a red guardada (`WlanConnect`) |
| T23 | S27 | delegated | in progress | formulario de contraseña + perfil XML + limpieza si falla |
| T24 | S22 | inline | pending | olvidar (`WlanDeleteProfile`) y desconectar |
| T25 | S25 | delegated | in progress | spike: `WlanSetInterface` da 87; WinRT `Radio` funciona |
| T26 | S22 | pending | pending | redes empresariales 802.1X — decisión de alcance |
| T27 | S22 | blocked | blocked | el campo de contraseña exige input de texto: la shell no tiene ninguno |
| T28 | S23 | delegated | done | 9 redes, alto fijo, scroll por rueda verificado en pantalla |
| T29 | S19 | delegated | done | mute → slider en 0; verificado en pantalla |
| T30 | S24 | delegated | done | orden verificado: 3 barras al final, empate por SSID |
| T31 | S26 | delegated | done | conectó a BEATRIZ_MENDOZA en vivo: Connecting → Connected, subió al tope con dot; desconectó y volvió a Idle |
| T36 | S18 | inline | done | centro de control v1: tiles Wi-Fi, Bluetooth, modo oscuro y micrófono + slider de volumen, chevron al panel de detalle, animación en el compositor. `PanelHost` + `shell::Panel` (ADR 0010); 17.783 checks, 0 failures |
| T37 | S18 | inline | done | notificaciones (antes T22, que se creía bloqueada por MSIX). `UserNotificationListener` **funciona desde el exe sin empaquetar**: historial con descartar por fila y "Clear all", contador, punto en el icono de la bar, toast propio con animación y clic que abre la app, banners de Windows suprimidos (ADR 0011). Falta verificar en una máquina donde el acceso esté `Unspecified` |
| T38 | S18 | inline | done | No molestar: tile en el Centro de Control; sin toast propio y silencia el sonido global de notificaciones de Windows mientras está activo (se restaura al apagarlo, al salir y tras un cierre brusco). No se persiste todavía |
| T39 | S18 | inline | done | brillo: slider en el Centro de Control, WMI para la pantalla interna y DDC/CI para el monitor principal, oculto si ninguna responde. **Verificado solo DDC/CI** (LF22T35); el camino WMI de portátiles no se ha ejecutado nunca. 17.964 checks |
| T40 | S18 | inline | done | selector de salida de audio: lista en el panel de volumen (siempre visible, punto de acento en la activa), chevron en el slider del Centro de Control, `Audio` sigue el dispositivo predeterminado. Cambiar el predeterminado usa `IPolicyConfig` (no documentada). **El cambio real de dispositivo no se ha probado**: la máquina tiene una sola salida |
| T41 | S18 | inline | done | persistencia de ajustes: `core::Settings` (parse/serialize, con tests) y `platform::SettingsStore` (`%APPDATA%\Bruma\settings.ini`, escritura atómica). Primer uso: No molestar sobrevive al reinicio (verificado: `quiet=1` silencia el sonido de Windows al arrancar). ADR 0012 |
| T42 | S18 | inline | done | bandeja del sistema: `Shell_TrayWnd` propia que reenvía a Explorer, `core::TrayRegistry` (con tests), iconos en tinta única dentro de la píldora del sistema, botón `⋯` con panel para elegir cuáles se ven (todos ocultos por defecto, persiste en `tray.shown`), clic izquierdo/derecho llega a la app. **Verificado con apps reales** (AltSnap, Windhawk, MacType, Mem Reduct, Windows Security). **Limitación:** apps que ignoran `TaskbarCreated` (NVIDIA) no llegan si arrancaron antes que Bruma; sin tooltips ni globos. ADR 0012 |
| T43 | S18 | inline | done | batería y planes de energía: quinto de seis iconos del sistema, antes de ajustes: batería dibujada con nivel y porcentaje siempre visibles (en una torre, llena al 100%), rayo al cargar, rojo con poca. Panel con porcentaje, estado y la lista de planes de Windows con punto en el activo; clic cambia de plan (`PowerSetActiveScheme`). `core::BatteryFromRaw` y `OrderPlans` con tests. Ajuste oculto `debug.battery` (`55`, `55c`, `55a`) para simular batería. **Sin verificar en hardware con batería** |
| T44 | S18 | inline | done | calendario: clic en el reloj abre un panel navegable (días, meses, años; flechas de mes y año, título que sube de página, teclado, rueda, botón Today). `core::CalendarState` y `core::MonthGrid` puros con tests; `ui::ComputeCalendarLayout`; `Slot::Clock` |
| T45 | S18 | inline | done | los banners de Windows no deben quedar apagados si Bruma muere: `WM_ENDSESSION`, `BrumaGuard.exe` (vigila el PID y repara al instante, colgado de Explorer) y entrada `RunOnce` con `--repair-banners`. ADR 0013. **Fin de sesión real y reinicio sin verificar** |
| T46 | S13 | inline | done | zona izquierda: avatar redondo con la foto de la cuenta (WinRT en un hilo aparte; iniciales mientras llega o sin foto) y nombre de la app con foco, tomado de los datos de versión del ejecutable (`core::PickAppName`, `core::Initials`). Sin acciones todavía |
| T47 | S13 | inline | done | menú del nombre de la app: clic abre minimizar, maximizar/restaurar y cerrar ventana sobre la ventana con foco (`core::WindowMenu` según el estilo de la ventana; `WM_SYSCOMMAND`, así la app puede preguntar si guardar). Sin menú en el escritorio ni en los hosts del shell. |
| T48 | S13 | inline | done | panel de perfil del avatar: banner, foto grande, nombre, usuario (o correo), tipo de cuenta (online/local) y nombre del equipo, con botón "Account settings" que abre Configuración > Tu información ; el banner es un cielo generado a partir del nombre de usuario (degradado con los tonos de la barra, niebla y estrellas, `ui::ComputeBannerSky`), distinto para cada cuenta y siempre el mismo (`core::AccountLabel`, `ui::ComputeAccountPanelLayout`, `shell::AccountPanel`, `ui::FillEllipseWithBitmap` compartido con la barra) |
| T49 | S14 | inline | done | isla colapsada con lo que suena de verdad: carátula, "Título – Artista" con elipsis y botón play/pausa que controla la sesión de Windows (`core::MediaState`/`MediaCaption`, `platform::Media` con hilo propio y Windows.Media.Control, layout con `mediaText` y `playPause`); sin sesión no se dibuja. Probado en vivo con un vídeo de YouTube: carátula, título y alternancia play/pausa |
| T50 | S14 | inline | done | isla expandida: panel bajo la barra, centrado, con carátula grande, título/artista, progreso con tiempos y anterior/play/siguiente; se abre al pulsar la isla y se cierra con Escape o al perder el foco; animación de escala y opacidad desde el centro en el compositor, respetando "Animation effects" de Windows (`shell::MediaPanel`, `ui::ComputeMediaPanelLayout`, pivote en `gfx::Surface`). Probado en vivo: apertura (fotograma intermedio), reposo, cierre con Escape. ADR 0015 |
| T51 | S14 | inline | done | reproductor expandido rediseñado (carátula grande centrada) y varias fuentes de medios: gana el último que empezó a sonar; el usuario puede elegir otra desde chips al pie del panel (solo con 2+ fuentes); la elegida se mantiene hasta que otra sesión nueva empiece a sonar; puntitos en la isla colapsada con 2+ fuentes | . Probado en vivo con una fuente (navegador): carátula grande centrada, sin pie. Pendiente de ver en vivo con 2+ fuentes (chips y puntitos): aqui solo hay una; la regla de seleccion y la geometria estan cubiertas por tests
| T52 | S14 | inline | done | contenedor de widgets en la isla: pestañas de iconos arriba (solo con 2+ widgets), la isla colapsada muestra el widget con actividad más reciente con puntitos para los demás; altura animada al cambiar de pestaña. Se construye con el segundo widget |
| T53 | S14 | inline | done | widget portapapeles dentro de la isla. Entrega 1 hecha: historial en memoria (`core::ClipboardHistory`: 25 elementos, sin repetidos, sin texto en blanco ni mayor de 20000 caracteres, nunca a disco) y escucha del sistema (`platform::ClipboardWatcher`, que respeta `ExcludeClipboardContentFromMonitorProcessing` y `CanIncludeInClipboardHistory`=0; el log solo anota longitudes). Probado en vivo: se guardan los textos normales y se omiten los marcados. Falta la entrega 2 (contenedor con pestanas, T52) y la 3 (pagina del portapapeles) |
| T54 | S14 | inline | done | widget temporizador dentro de la isla |
| T55 | S14 | inline | done | isla en reposo: fecha + clima (Open-Meteo), sin portapapeles fijo |
| T56 | S14 | inline | done | widget de clima en la isla (por defecto sin música ni timers) |
| T32 | S33 | inline | in progress | fase 1: modelo core (`NormalizeDevices`, `SameDevices`, `CompareOrdinal`) con 16 tests / 43 checks, 100% de la lógica nueva. fase 2: panel completo (header con switch del radio, lista de emparejados con estado real, estados vacíos por situación, "Pair new device" → vista de escaneo con progreso, errores traducidos y Cancel, menú "Remove device", scroll). Reglas en `core::PairingSession`/`NoticeFor`, geometría en `ui::ComputeBluetoothPanelLayout`; 17.577 checks 0 failures (13.137 previos intactos). Verificado en pantalla: panel, vista de escaneo, radio off/on con "Bluetooth is off" y Pair inerte, Escape cierra, click afuera cierra, reabrir resetea. **Falta**: emparejar/quitar contra hardware real — esta máquina tiene 0 emparejados y no apareció ningún dispositivo cercano |
| T33 | S33 | inline | done | **Hardware real: control Xbox por BLE.** Síntoma: `bluetooth: adapter on, 0 paired device(s)` con el control conectado. Causa: el selector clásico (`System.Devices.Aep.ProtocolId {E0CBF06C-...}`) nunca devuelve dispositivos LE, y el control se empareja como LE (`BluetoothLE#...`); además Windows contesta `Pairing.IsPaired() == false` para él estando conectado. Fix: se enumeran las dos familias (clásica + LE) en lista y escaneo, el estado del enlace se lee con `BluetoothLEDevice.ConnectionStatus`, y `paired = IsPaired || connected` (`core::IsPairedState`). Duplicados de modo dual se colapsan por dirección (`core::DeviceKeyFromId`, tests) y el escaneo descarta lo que ya está en la lista (`core::ContainsDevice`, tests). El escaneo pasó a un hilo trabajador: la investigación de Windows tarda **30.013 ms / 30.015 ms** por familia (medido) y congelaba la barra entera; ahora el panel sigue respondiendo (`Responding=True`) y muestra "Searching for devices." con spinner. Verificado en pantalla: lista con "Xbox Wireless Controller / Connected" + punto de acento, "1 device", escaneo que NO lo ofrece como "Ready to pair", Cancel vuelve a la lista. `17.613 checks, 0 failures`. **Falta**: quitar el emparejamiento contra el control real (no se probó: dejaría al usuario sin control) |
| T34 | S33 | inline | done | **S33 cerrado contra hardware: quitar, emparejar y escanear.** Reporte del usuario: (1) quitar el emparejamiento no hace nada, (2) el escaneo tarda ~30 s y Windows notifica el control antes que la shell, (3) emparejar desde la shell da error. Causas medidas: (1) `AlreadyUnpaired` se mapeaba a �xito y el selector "paired" tambi�n devuelve todo lo cacheado (`(IsPaired:=True OR IssueInquiry:=False)`), as� que la fila volv�a; (2) `FindAllAsync` **y** `DeviceWatcher` s�lo contestan al cerrar la ventana de investigaci�n (primera fila a **30.210 ms**) y el AEP cache devolvi� **0** dispositivos aun con el control anunciando; (3) `PairAsync()` sin par�metros no registra ceremonia, el control pide confirmaci�n y Windows contesta `RequiredHandlerNotRegistered` (16). Fixes: `core::KeepOnlyPaired`/`IsPairedRow`, `core::UnpairTargets` (todos los endpoints del mismo equipo) y `core::DecideRemoval` (se relee la lista, no se conf�a en el status); `Pairing().Custom()` + `PairingRequested` + `Accept()` sobre `ConfirmOnly` con reintento acotado (`core::ShouldRetryPair`), y `PairFailure::NeedsPin` para lo que pide PIN; escaneo con `BluetoothLEAdvertisementWatcher` resuelto por `BluetoothLEDevice.FromBluetoothAddressAsync` (39 ms, mismo id AEP) + la investigaci�n de fondo, con `Bluetooth::StopScan` al cerrar la vista. Medido con `tools/bt_probe.exe`: **primera fila a 326 ms** (antes 30.210 ms), **pair 1.439 ms** (`status 0 (paired), confirmed=yes`), **unpair 259 ms** (`unpaired (0)`, `still paired: no`, 1 fila -> 0). `17.670 checks, 0 failures`. ADR 0008 |
| T35 | S33 | inline | done | **Ciclo de radio y menú que retenía el mouse.** Reporte: (1) apagar y prender el bluetooth con algo emparejado tarda ~5 s en volver la fila aunque el control reconecta enseguida; (2) quitar un dispositivo y, sin cerrar el panel, el switch y "Pair new device" no responden, como si la ventana estuviera bloqueada, y se arregla cerrando y reabriendo. Medido con `tools/bt_probe radio` (nuevo): antes **10.5 s** desde que `SetAdapterOn(true)` contesta (12.7 s desde el click), después **0.8–1.6 s**. Causas: (1a) la lectura inmediata tras prender contesta vacío y consumía el flag que era la única razón para releer, así que la fila esperaba el rescaneo periódico de 40 polls = 10 s; (1b) los dos `DeviceWatcher` contestan `Stopped` cuando el radio se apaga y nada los reiniciaba (medido con log temporal: el control volvió a Windows a los 750 ms y el panel no se enteró). (2) el menú contextual toma la captura del mouse al presionar y **`ShowWindow(SW_HIDE)` no la libera** (medido aislado y en el panel real: `hwndCapture` seguía siendo `BrumaBluetoothMenu visible=0`), así que todo click posterior iba a una ventana invisible; clickear la barra activa y libera la captura, de ahí que reabrir lo arreglara. Fixes: `core::ListRefresh` (tests, 19 checks) decide la cadencia y lee en cada poll mientras el radio se asienta, `NoteAdapter` reinicia los watchers en `Off → On`, y `CloseMenu` hace `ReleaseCapture()` en los paneles de Bluetooth y de Wi-Fi. Verificado: captura `00000000` después del fix; `17.689 checks, 0 failures`. ADR 0009 |

## Log

L1 (original): "okey, quiero hacer un proyecto de una shell para windows estilo linux con toda la apreciencia, con su file explorer, etc. En qué lenguaje me recomiendas hacerlo"

L2: "En realidad no quiero tilings. quiero algo como windows, pero con mejor aspecto con una shell muy buena, con animaciones de interacciones, de sensaciones, etc"

L3: "Mira por ejemplo esta bar [Image 1] me gusta mucho, la podemos copiar tal cual"

L4: "Listo, el repo está vacio y es este: https://github.com/DavidRaveloU/Bruma"

L5: "Vale, lo primero es hacer es: 1. Que esté siempre por encima y cuando haya full screen desaparezca. 2. Que tenga su espacio, justo como hace las barras de los SO, es decir, no tape las ventanas maximizadas"

L6: "Una pregunta antes de seguir. Si tienes la estructura bien de carpetas, verdad? que infraestructura vas a usar? Tiene que ser sólida, reutilizable y organizada"

L7: "Dale"

L8: "Vale, otra cosa que debes tener en cuenta: Maneja siempre que se vea bien para cualquier pantalla. Okey? Por otro lado, usa las skills de ecc, son buenas, delega subagentes. Te quedó todo claro?"

L9: "Vale, ahora quiero explicarte cada parte del bar: lado izquierdo: Son los workspaces (desktops). Centro: Es un dynamic island, tiene reproductor, pero la idea es hacerlo completo con muchas cosas al hacer click. Lado derecho: Controles de sistemas (wifi, settings, sounds, etc); adempas tiene botón de apagado donde tendrá opciones de apagar, hibernar, reiniciar, etc; por otro lado hora y fecha; y tambien debe tener system tray"

L10: "Vale, por cual parte de la bar quiere empezar a hacer cosas reales, actualmente todo es estático y no funciona. Qué lado es mas facil de momento"

L11: "Ojo aquí porque el icono de settings no es para abrir settings, sino es un centro de control con notificaciones, opciones para encender y apagar, etc. Para el botón de volumen, al hacer click se puede alternarlo, como está ahora, pero la idea es que tambien funcione el hover donde haya un slider para ajustarlo. Obviamante flotante. El icono de internet lo mismo: Será un fotante donde se puede las redes wifi, se puede conectar a ellas, etc; el icono de internet será diferente dependiendo del estado, si la conexión es por ethernet se muestra un icono, si es wifi otro icono, si no está contectado será el icono actual y si no hay internet será otro icono"

L12: "Tiene que ser el sistem completo de conexion de internet, permitiendo conectar a una nueva, conectar a una que ya tenia guardad, permitir apagar el wifi, permitir olvidar, etc. Es todo el sistema"

L13: "Vale, aparece un texto que dice "2 more networks" No sí es estatico o si realmente hay dos más, pero la idea no es decir limitar el número de redes, hay que mostrarlas todas. Lo único que si debemos hacer es habilitar el scroll interno para verlas todas, es decir, el alto de la ventana está bien, pero si debemos mostrar todas las redes, para eso se habilita el scroll. Por otro lado, usa un subagente aparte para que solucione un problema con el volumen, y es que al mutear el sonido, la barra del volumen sigue al maximo, no tiene sentido que mute el audio y que la barra del volumen esté al maximo"

L14: "vale, actualmente tengo un dispositivo conectado, un control xbox"

L15: "vale, tres cosas: 1. El quitar parejamiento funciona. 2. El buscar dispositivo demora, es decir, control xbox ya fue detectado por windows (no nuestra shell) y me sale la notificacion de emparejar, pero yo al darle en buscar dispositivos (en nuestra shell) se demora como 30 segundos en mostrar el control xbox, Eso quiere decir que sale mas rapido empejarlo con notificacion de windows que con nuestra shell. 3. El emparejamiento de nuestra shell no funciona, dice error de emprejamiento"

L16: "ahora si, todo el emparejamiento funciona y la busqueda es eficiente, muy bien. Lo que hay que hacer ahora es arreglar un par de problemas: 1. Si desactivo el bluetooth y lo vuelo a activar mientras tengo algo emparejado, se demora aprox 5 segundos en aparecer en la lista. Es decir, apago y prendo mientras el control está emparejado y el mando conecta enseguida apenas prendo, pero en la lista se demora en aparece. 2. Hay un bug, si remuevo un dispotivo y luego quiero emparejar uno, la ventana completa no funciona, es decir, si remuevo un dospitivo y sin cerrar la ventana intento desactivar el bluetooth o darle al botón para emparejar uno nuevo, no funcionan, es como si la ventana estuviese bloqueada, para solucionarlo debo cerrar la ventana de bluetooth y volver a abrir y ahí si funciona todo normalmente"

Auditoría delegada (skill `impeccable`), hallazgos pendientes:
- Escalado de texto de accesibilidad ("hacer el texto más grande") no implementado: fuentes fijas en DIP, sin leer `TextScaleFactor` ni `WM_SETTINGCHANGE`.
- Targets táctiles de 14 DIP = 14 epx, por debajo del mínimo de 23 epx de Microsoft. No hay click handler todavía, así que no rompe nada hoy.
- Ultrawide deja 3.037 DIP vacíos entre la pill izquierda y el reloj; falta un rail con ancho máximo.
- Fecha con orden MM/dd hardcodeado; el ancho del reloj es un presupuesto fijo de 150 DIP con elipsis como respaldo.
- Alto de barra fijo: 50 DIP reservados son 13,9% de la pantalla a 300% de escalado.

Decisiones:
- Nada de inyección de DLL en fase 1. Para consistencia visual de ventanas ajenas se usa `DwmSetWindowAttribute` cross-process (pendiente spike).
- Paleta aproximada hasta tener el PNG original; los tokens exactos se miden del archivo.
