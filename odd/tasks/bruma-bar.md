# Bruma — Barra flotante

Objetivo: shell flotante para Windows con acabado premium (sin tiling), empezando por la barra superior.
Stack: C++20, Win32, Direct2D, DirectComposition (`IDCompositionSurface`).
Build: CMake + MSVC (Visual Studio 18 2026), x64. Repo: github.com/DavidRaveloU/Bruma

## Specs

S1. La barra es flotante: no reserva work area, se dibuja por encima del contenido, con márgenes respecto al borde superior y esquinas redondeadas, fondo oscuro translúcido y borde de 1px.
S2. La barra se organiza en grupos tipo pill (contenedores redondeados) separados: cluster izquierdo (launcher, clipboard, dots), media centrado, cluster derecho (reloj, layout de teclado, iconos de sistema, power).
S3. El reloj muestra hora y fecha y se actualiza solo, repintando únicamente cuando el texto cambia.
S4. Un solo color de acento (teal); el resto de los iconos es monocromo gris.
S5. Espaciados en ritmo de 4/8 DIP; sin posiciones centradas a mano.
S6. Render por DirectComposition sobre ventana `WS_EX_NOREDIRECTIONBITMAP` con alfa por píxel (sin `WS_EX_LAYERED`), preparado para animar transforms en el hilo de composición más adelante.
S7. Click derecho sobre la barra cierra la app (herramienta de desarrollo, se quita antes de empaquetar).
S8. La barra reserva su franja superior en el work area con `SHAppBarMessage` (`ABM_NEW` / `ABM_SETPOS`), de modo que una ventana maximizada nunca queda debajo de ella.
S9. Cuando la ventana en primer plano cubre el monitor completo, la barra se oculta; al salir del fullscreen vuelve a mostrarse, siempre por encima de las demás ventanas.
S10. El repo está dividido en librerías estáticas por capa (`core`, `platform`, `gfx`, `ui`, `shell`, `app`) con dependencias en un solo sentido; la geometría es matemática pura cubierta por tests sin GPU; el log escribe en `%LOCALAPPDATA%\Bruma\logs`.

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

## Log

L1 (original): "okey, quiero hacer un proyecto de una shell para windows estilo linux con toda la apreciencia, con su file explorer, etc. En qué lenguaje me recomiendas hacerlo"

L2: "En realidad no quiero tilings. quiero algo como windows, pero con mejor aspecto con una shell muy buena, con animaciones de interacciones, de sensaciones, etc"

L3: "Mira por ejemplo esta bar [Image 1] me gusta mucho, la podemos copiar tal cual"

L4: "Listo, el repo está vacio y es este: https://github.com/DavidRaveloU/Bruma"

L5: "Vale, lo primero es hacer es: 1. Que esté siempre por encima y cuando haya full screen desaparezca. 2. Que tenga su espacio, justo como hace las barras de los SO, es decir, no tape las ventanas maximizadas"

L6: "Una pregunta antes de seguir. Si tienes la estructura bien de carpetas, verdad? que infraestructura vas a usar? Tiene que ser sólida, reutilizable y organizada"

L7: "Dale"

Decisiones:
- Nada de inyección de DLL en fase 1. Para consistencia visual de ventanas ajenas se usa `DwmSetWindowAttribute` cross-process (pendiente spike).
- Paleta aproximada hasta tener el PNG original; los tokens exactos se miden del archivo.
