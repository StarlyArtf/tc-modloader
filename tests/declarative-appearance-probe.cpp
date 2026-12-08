#define TC_KIND_ORACLE_ENTRY run_kind_oracle
#include "kind-oracle-probe.cpp"
#undef TC_KIND_ORACLE_ENTRY
#include "independent-kind-menu-tree.hpp"
#include "../sdk/tc_board_model.h"
#include <GL/gl.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>

namespace {

struct Point { int x, y; };
struct Vec { float x, y; };
struct Placement { uint32_t kind; Point at; unsigned rotation; };
constexpr Placement placements[] = {
    {125, {-13, -7}, 0}, {125, {0, -7}, 1}, {125, {13, -7}, 2},
    {125, {-13, 6}, 3}, {126, {0, 6}, 0}
};
constexpr Point pins[] = {{-1,-2},{-1,-1},{-1,0},{-1,1},{5,-1},{5,1}};
using Image = void(*)(void*,uint64_t,Vec,Vec,Vec,Vec,Vec,Vec,Vec,Vec,uint32_t);
using ReloadMenu = void(*)(void*,void*,int);
using Hit = int64_t(*)(void*,int32_t);
using GetIo = void*(*)();
using MousePosition = void(*)(void*,float,float);
using MouseButton = void(*)(void*,int,bool);
Image drawOriginal = nullptr;
ReloadMenu reloadOriginal = nullptr;
GetIo getIo = nullptr;
MousePosition addMousePosition = nullptr;
MouseButton addMouseButton = nullptr;
Hit hit = nullptr;
bool menuSeen = false, reopening = false, loadedLevel = false, done = false;
bool refreshed = false, checked = false;
unsigned levelFrames = 0;
unsigned paletteStep = 0;
unsigned menuSettleFrames = 0;
unsigned previewStage = 0;
bool previewSeen = false;
size_t submitted = 0;
uint64_t pending = 0;
std::string evidence;
std::map<uint64_t, unsigned> spriteKinds;
struct SpriteInfo {
    int width=0, height=0;
    Vec bodyCentre{};
    std::vector<unsigned char> pixels;
};
std::map<unsigned, SpriteInfo> spriteInfo;
struct Draw {
    unsigned kind, rotation;
    Vec p0, centre, bodyCentre, axisX, axisY, unitX, unitY;
    float scale;
};
std::vector<Draw> drawings;
std::vector<Draw> verifiedDrawings;
std::optional<Draw> previewDraw;
std::optional<Draw> handPlacedDraw;
std::set<uint64_t> seededIds;
unsigned selectionStage = 0;
bool selectionSeen = false;
unsigned selectionSettle = 0;
uint64_t handPlacedId = 0;
uint64_t handPlacedIndex = 0;
tc::TCBoardModel selectionModel;
bool spritesVerified = false;

Point rotate(Point point, unsigned turns) {
    while (turns--) point = {-point.y, point.x};
    return point;
}

bool captureFrame(const char* name) {
    GLint viewport[4]{};
    glGetIntegerv(GL_VIEWPORT,viewport);
    const int width = viewport[2], height = viewport[3];
    if (width <= 0 || height <= 0 || width > 8192 || height > 8192) return false;
    std::vector<unsigned char> pixels(size_t(width)*height*4);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(viewport[0],viewport[1],width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    std::ofstream file(data_folder / name,std::ios::binary);
    if (!file) return false;
    const uint32_t bytes = uint32_t(width)*height*4u;
    unsigned char header[54]{};
    header[0]='B'; header[1]='M';
    const auto put32=[&](int at,uint32_t value) {
        for (int i=0;i<4;++i) header[at+i]=static_cast<unsigned char>(value>>(8*i));
    };
    put32(2,54u+bytes); put32(10,54u); put32(14,40u);
    put32(18,uint32_t(width)); put32(22,uint32_t(-height));
    header[26]=1; header[28]=32; put32(34,bytes);
    file.write(reinterpret_cast<const char*>(header),sizeof(header));
    std::vector<unsigned char> row(size_t(width)*4);
    for (int y=0;y<height;++y) {
        const auto* source=pixels.data()+size_t(height-1-y)*width*4u;
        for (int x=0;x<width;++x) {
            row[size_t(x)*4]=source[size_t(x)*4+2];
            row[size_t(x)*4+1]=source[size_t(x)*4+1];
            row[size_t(x)*4+2]=source[size_t(x)*4];
            row[size_t(x)*4+3]=255;
        }
        file.write(reinterpret_cast<const char*>(row.data()),row.size());
    }
    return true;
}

unsigned spriteKind(uint64_t texture) {
    if (const auto known = spriteKinds.find(texture); known != spriteKinds.end()) return known->second;
    if (!wglGetCurrentContext() || texture > UINT32_MAX || !glIsTexture(static_cast<GLuint>(texture))) return 0;
    GLint previous = 0, width = 0, height = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(texture));
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &height);
    unsigned kind = 0;
    if ((width == 220 && height == 100) || (width == 240 && height == 100)) {
        std::vector<unsigned char> pixels(size_t(width) * height * 4);
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        const int sampleX = width == 220 ? 170 : 180;
        const auto* sample = pixels.data() + 4 * ((height / 2) * width + sampleX);
        if (width == 220 && sample[0] == 255 && sample[1] == 0 && sample[2] == 255) kind = 125;
        if (width == 240 && sample[0] == 0 && sample[1] == 255 && sample[2] == 255) kind = 126;
        if (kind) {
            int minX = width, minY = height, maxX = -1, maxY = -1;
            for (int y = 0; y < height; ++y) {
                for (int x = 0; x < width; ++x) {
                    const auto* pixel = pixels.data() + 4 * (y * width + x);
                    const bool body = kind == 125
                        ? pixel[0] == 255 && pixel[1] == 0 && pixel[2] == 255
                        : pixel[0] == 0 && pixel[1] == 255 && pixel[2] == 255;
                    if (!body) continue;
                    if (x < minX) minX = x;
                    if (x > maxX) maxX = x;
                    if (y < minY) minY = y;
                    if (y > maxY) maxY = y;
                }
            }
            if (maxX >= 0)
                spriteInfo[kind] = {width, height,
                                    {(minX + maxX + 1) * 0.5f, (minY + maxY + 1) * 0.5f},
                                    std::move(pixels)};
        }
    }
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previous));
    spriteKinds.emplace(texture, kind);
    return kind;
}

void draw(void* list,uint64_t texture,Vec p0,Vec p1,Vec p2,Vec p3,
          Vec u0,Vec u1,Vec u2,Vec u3,uint32_t color) {
    drawOriginal(list,texture,p0,p1,p2,p3,u0,u1,u2,u3,color);
    (void)list;
    if (done) return;
    const unsigned kind = spriteKind(texture);
    if (!kind) return;
    if (spritesVerified && previewStage == 0) return;
    const float x = p1.x - p0.x, y = p1.y - p0.y;
    const float width = std::hypot(x,y), height = std::hypot(p3.x-p0.x,p3.y-p0.y);
    const auto& info = spriteInfo[kind];
    if (!info.width || !info.height) return;
    const float cellsX = info.width / 20.f;
    const float cellsY = info.height / 20.f;
    if (height <= 0 || std::abs(width/height - cellsX/cellsY) > 0.04f) return;
    const unsigned rotation = std::abs(x) > std::abs(y) ? (x > 0 ? 0 : 2) : (y > 0 ? 1 : 3);
    const Vec centre{(p0.x+p2.x)/2,(p0.y+p2.y)/2};
    const float u = info.bodyCentre.x / info.width;
    const float v = info.bodyCentre.y / info.height;
    Draw entry;
    entry.kind = kind;
    entry.rotation = rotation;
    entry.p0 = p0;
    entry.centre = centre;
    entry.bodyCentre = {
        p0.x + u*(p1.x-p0.x) + v*(p3.x-p0.x),
        p0.y + u*(p1.y-p0.y) + v*(p3.y-p0.y)
    };
    entry.unitX = {(p1.x-p0.x)/cellsX,(p1.y-p0.y)/cellsX};
    entry.unitY = {(p3.x-p0.x)/cellsY,(p3.y-p0.y)/cellsY};
    entry.axisX = {p1.x-p0.x,p1.y-p0.y};
    entry.axisY = {p3.x-p0.x,p3.y-p0.y};
    entry.scale = width/cellsX;
    drawings.push_back(entry);
}

BOOL CALLBACK findGameWindow(HWND candidate,LPARAM data) {
    DWORD owner = 0;
    GetWindowThreadProcessId(candidate,&owner);
    if (owner != GetCurrentProcessId() || !IsWindowVisible(candidate)) return TRUE;
    RECT client{};
    if (!GetClientRect(candidate,&client) || client.right < 320 || client.bottom < 240) return TRUE;
    *reinterpret_cast<HWND*>(data) = candidate;
    return FALSE;
}

HWND paletteWindow() {
    HWND window = nullptr;
    EnumWindows(findGameWindow,reinterpret_cast<LPARAM>(&window));
    return window;
}

void movePalettePointer(float x,float y,bool held=false) {
    HWND window = paletteWindow();
    if (!window) {
        static bool logged = false;
        if (!logged) logLine("appearance: component menu window unavailable");
        logged = true;
        return;
    }
    POINT screen{static_cast<LONG>(x),static_cast<LONG>(y)};
    ClientToScreen(window,&screen);
    if (GetForegroundWindow() != window) {
        SetForegroundWindow(window);
        if (GetForegroundWindow() != window) {
            ShowWindow(window,SW_RESTORE);
            SetWindowPos(window,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_SHOWWINDOW);
            SetForegroundWindow(window);
        }
    }
    SetCursorPos(screen.x,screen.y);
    PostMessageW(window,WM_MOUSEMOVE,held ? MK_LBUTTON : 0,
                 MAKELPARAM(static_cast<int>(x),static_cast<int>(y)));
}

void setPaletteButton(bool down) {
    HWND window = paletteWindow();
    if (!window) return;
    POINT cursor{};
    if (!GetCursorPos(&cursor)) return;
    ScreenToClient(window,&cursor);
    const LPARAM point = MAKELPARAM(cursor.x,cursor.y);
    PostMessageW(window,down ? WM_LBUTTONDOWN : WM_LBUTTONUP,
                 down ? MK_LBUTTON : 0,point);
    INPUT input{};
    input.type=INPUT_MOUSE;
    input.mi.dwFlags=down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
    SendInput(1,&input,sizeof(input));
}

void drivePreview() {
    if (!checked || menuSettleFrames < 10 || previewStage >= 10001 || !getIo ||
        !addMousePosition || !addMouseButton) return;
    void* io = getIo();
    Vec display{};
    std::memcpy(&display,static_cast<const unsigned char*>(io)+8,sizeof(display));
    if (display.x < 100 || display.y < 100) return;
    const float cardX = display.x-360.f, cardY = display.y*0.1025f+86.f;
    const float targetX = display.x*0.70f, targetY = display.y*0.72f;
    if (previewStage == 0) {
        addMousePosition(io,cardX,cardY);
        movePalettePointer(cardX,cardY);
        addMouseButton(io,0,true);
        setPaletteButton(true);
        logLine(format("appearance: preview press at %.0f,%.0f",cardX,cardY));
        previewStage = 1;
        return;
    } else if (previewStage == 1) {
        addMousePosition(io,cardX,cardY);
        movePalettePointer(cardX,cardY);
        addMouseButton(io,0,false);
        setPaletteButton(false);
        previewStage = 2;
        return;
    } else if (previewStage < 10) {
        addMousePosition(io,targetX,targetY);
        movePalettePointer(targetX,targetY);
        if (previewStage == 2) {
            logLine(format("appearance: preview move to %.0f,%.0f",targetX,targetY));
        }
        ++previewStage;
        return;
    } else if (previewStage == 10) {
        addMousePosition(io,targetX,targetY);
        movePalettePointer(targetX,targetY);
        addMouseButton(io,0,true);
        setPaletteButton(true);
        previewStage = 11;
        return;
    } else {
        addMousePosition(io,targetX,targetY);
        movePalettePointer(targetX,targetY);
        addMouseButton(io,0,false);
        setPaletteButton(false);
        previewStage = 10001;
        logLine("appearance: declaration dropped through the normal placement gesture");
        return;
    }
}

void driveSelection() {
    if (!previewSeen || previewStage < 10001 || selectionSeen || !handPlacedDraw ||
        !selectionModel.valid() || verifiedDrawings.empty() || !getIo ||
        !addMousePosition || !addMouseButton) return;
    if (selectionStage == 0) {
        TCBoardApiV6 board{};
        TCGameHandle current{};
        TCGameHandle components[32]{}, wires[32]{};
        TCBoardObjectBuffersV1 buffers{};
        buffers.size=sizeof(buffers);buffers.version=TC_BOARD_OBJECT_SNAPSHOT_VERSION_1;
        buffers.components=components;buffers.component_capacity=std::size(components);
        buffers.wires=wires;buffers.wire_capacity=std::size(wires);
        TCBoardObjectSnapshotV1 snapshot{};
        snapshot.size=sizeof(snapshot);
        if (tc::boardService(host,&board)!=TC_SERVICE_OK ||
            board.get_current(board.context,&current)!=TC_HANDLE_OK ||
            board.capture_objects(board.context,&current,&snapshot,sizeof(snapshot),&buffers)!=TC_SNAPSHOT_OK)
            return;
        for (uint64_t index=0;index<snapshot.component_written;++index) {
            TCComponentInfoV1 info{};
            info.size=sizeof(info);
            if (board.read_component(board.context,components+index,&info,sizeof(info))!=TC_SNAPSHOT_OK ||
                info.kind!=handPlacedDraw->kind || seededIds.count(info.id)) continue;
            handPlacedId=info.id;
            handPlacedIndex=index;
            selectionStage=1;
            selectionSettle=0;
            logLine(format("appearance: hand-placed component index=%llu id=%llu",
                           static_cast<unsigned long long>(index),
                           static_cast<unsigned long long>(info.id)));
            return;
        }
        return;
    }
    void* io = getIo();
    const Vec target = handPlacedDraw->bodyCentre;
    if (selectionStage == 1) {
        addMousePosition(io,target.x,target.y);
        movePalettePointer(target.x,target.y);
        addMouseButton(io,0,true);
        setPaletteButton(true);
        selectionStage = 2;
        selectionSettle = 0;
        logLine(format("appearance: selecting component at %.0f,%.0f",target.x,target.y));
    } else if (selectionStage == 2) {
        addMousePosition(io,target.x+8.f,target.y);
        movePalettePointer(target.x+8.f,target.y,true);
        addMouseButton(io,0,true);
        if (++selectionSettle >= 15) {
            addMouseButton(io,0,false);
            setPaletteButton(false);
            selectionStage = 3;
            selectionSettle = 0;
        }
    } else if (selectionStage == 3) {
        if (!selectionModel.isComponentSelected(handPlacedIndex)) {
            static bool logged = false;
            if (!logged) {
                logged = true;
                logLine(format("appearance: selection after click count=%llu index=%u id=%u",
                    static_cast<unsigned long long>(selectionModel.selectedComponentCount()),
                    selectionModel.isComponentSelected(handPlacedIndex)?1u:0u,
                    selectionModel.isComponentSelected(handPlacedId)?1u:0u));
            }
            return;
        }
        logLine("appearance: hand-placed component selection confirmed");
        if (!captureFrame("selection.bmp"))
            logLine("appearance: selection screenshot unavailable");
        const Vec transparent{
            handPlacedDraw->centre.x - handPlacedDraw->unitX.x*3.f,
            handPlacedDraw->centre.y - handPlacedDraw->unitX.y*3.f
        };
        addMousePosition(io,transparent.x+8.f,transparent.y);
        movePalettePointer(transparent.x+8.f,transparent.y,true);
        addMouseButton(io,0,true);
        setPaletteButton(true);
        selectionStage=4;
        selectionSettle = 0;
        logLine(format("appearance: clicking transparent margin at %.0f,%.0f",
                       transparent.x,transparent.y));
    } else if (selectionStage == 4) {
        const Vec transparent{
            handPlacedDraw->centre.x - handPlacedDraw->unitX.x*3.f,
            handPlacedDraw->centre.y - handPlacedDraw->unitX.y*3.f
        };
        addMousePosition(io,transparent.x,transparent.y);
        movePalettePointer(transparent.x,transparent.y);
        addMouseButton(io,0,true);
        if (++selectionSettle >= 15) {
            addMouseButton(io,0,false);
            setPaletteButton(false);
            selectionStage=5;
            selectionSettle=0;
        }
    } else if (selectionStage == 5 && selectionModel.selectionEmpty()) {
        selectionSeen=true;
        logLine("appearance: transparent margin cleared selection without selecting");
    }
}

void drivePalette() {
    if (!getIo || !addMousePosition || !addMouseButton) return;
    void* io = getIo();
    if (!io) return;
    Vec display{};
    std::memcpy(&display,static_cast<const unsigned char*>(io)+8,sizeof(display));
    if (display.x < 100 || display.y < 100) return;
    const float tabX = display.x-45.f, tabY = display.y*0.1025f;
    const float categoryX = display.x-225.f;
    const float listX = display.x-360.f, listY = tabY+86.f;
    if (paletteStep == 0) {
        addMousePosition(io,tabX,tabY);
        movePalettePointer(tabX,tabY);
        addMouseButton(io,0,true);
        logLine(format("appearance: opening the Bit menu at %.0f,%.0f",tabX,tabY));
        ++paletteStep;
    } else if (paletteStep == 1) {
        addMousePosition(io,tabX,tabY);
        movePalettePointer(tabX,tabY);
        addMouseButton(io,0,false);
        ++paletteStep;
    } else if (paletteStep == 2) {
        addMousePosition(io,categoryX,tabY);
        movePalettePointer(categoryX,tabY);
        addMouseButton(io,0,true);
        logLine(format("appearance: opening the Logic category at %.0f,%.0f",categoryX,tabY));
        ++paletteStep;
    } else if (paletteStep == 3) {
        addMousePosition(io,categoryX,tabY);
        movePalettePointer(categoryX,tabY);
        addMouseButton(io,0,false);
        ++paletteStep;
    } else {
        addMousePosition(io,listX,listY);
        movePalettePointer(listX,listY);
        if (paletteStep == 4) {
            logLine(format("appearance: probing component list at %.0f,%.0f",listX,listY));
            ++paletteStep;
        }
    }
}

void reloadMenu(void* model,void* context,int mode) {
    reloadOriginal(model,context,mode);
    const auto kinds = independent_menu_test::kinds(context);
    if (kinds[125] && kinds[126]) {
        if (!menuSeen) {
            logLine(format("appearance: kind 125 menu path=\"%s\"",
                           independent_menu_test::pathForKind(context,125).c_str()));
            logLine(format("appearance: kind 126 menu path=\"%s\"",
                           independent_menu_test::pathForKind(context,126).c_str()));
            const auto* tree = static_cast<const unsigned char*>(context)+0xd948;
            const auto* bit = independent_menu_test::childSequence(tree,"Bit");
            const auto* logic = independent_menu_test::childSequence(bit,"Logic");
            const auto items = independent_menu_test::leaves(logic);
            std::string order;
            for (const auto& item : items) {
                if (!order.empty()) order += ", ";
                order += format("%u:%s",item.first,item.second.c_str());
            }
            logLine(format("appearance: Bit/Logic order (%u): %s",
                           static_cast<unsigned>(items.size()),order.c_str()));
        }
        menuSeen = true;
    }
}

void result(const std::string& message) {
    done = true;
    logLine(message);
    std::ofstream report(data_folder / "appearance.tmp");
    report << message << '\n' << evidence;
    report.close();
    std::filesystem::rename(data_folder / "appearance.tmp", data_folder / "appearance.txt");
}

bool checkMarkers(const Draw& entry,float tolerance,float* maxError,std::string* failure) {
    struct Marker { Vec local; unsigned char rgb[3]; const char* name; };
    constexpr Marker markers[] = {
        {{-0.5f,-1.5f},{255,0,0},"top-left"},
        {{ 4.5f,-1.5f},{0,255,0},"top-right"},
        {{-0.5f, 1.5f},{0,0,255},"bottom-left"},
        {{ 4.5f, 1.5f},{255,255,0},"bottom-right"},
        {{ 0.f, 0.f},{255,255,255},"origin"},
        {{ 1.f,-1.f},{0,128,0},"asymmetric"},
        {{-1.f,-2.f},{255,128,0},"in0"},
        {{-1.f,-1.f},{255,128,0},"in1"},
        {{-1.f, 0.f},{255,128,0},"in2"},
        {{-1.f, 1.f},{255,128,0},"in3"},
        {{ 5.f,-1.f},{0,128,255},"out0"},
        {{ 5.f, 1.f},{0,128,255},"out1"},
    };
    const auto& info = spriteInfo[entry.kind];
    if (!info.width || !info.height) return false;
    for (const auto& marker : markers) {
        const int px = static_cast<int>(std::lround(info.width*0.5f + marker.local.x*20.f));
        const int py = static_cast<int>(std::lround(info.height*0.5f + marker.local.y*20.f));
        if (px < 0 || py < 0 || px >= info.width || py >= info.height) return false;
        const auto* pixel = info.pixels.data() + 4*(py*info.width + px);
        if (pixel[0] != marker.rgb[0] || pixel[1] != marker.rgb[1] ||
            pixel[2] != marker.rgb[2]) {
            if (failure) *failure=std::string("marker pixel ")+marker.name;
            return false;
        }
        const float u = px / static_cast<float>(info.width);
        const float v = py / static_cast<float>(info.height);
        const Vec actual{
            entry.p0.x + u*entry.axisX.x + v*entry.axisY.x,
            entry.p0.y + u*entry.axisX.y + v*entry.axisY.y
        };
        const Vec expected{
            entry.centre.x + marker.local.x*entry.unitX.x + marker.local.y*entry.unitY.x,
            entry.centre.y + marker.local.x*entry.unitX.y + marker.local.y*entry.unitY.y
        };
        const float error = std::hypot(actual.x-expected.x,actual.y-expected.y);
        if (maxError) *maxError = std::max(*maxError,error/entry.scale);
        if (error > tolerance) {
            if (failure) *failure=std::string("marker placement ")+marker.name;
            return false;
        }
    }
    return true;
}

bool checkDrawings() {
    std::array<const Draw*,std::size(placements)> found{};
    for (const auto& draw : drawings)
        for (size_t i = 0; i < std::size(placements); ++i)
            if (draw.kind == placements[i].kind && draw.rotation == placements[i].rotation) found[i] = &draw;
    for (const auto* entry : found) if (!entry) return false;
    const auto& first = *found.front();
    float maxBodyError = 0.f, maxMarkerError = 0.f;
    const auto turn = [](Vec value,unsigned turns) {
        while (turns--) value = {-value.y,value.x};
        return value;
    };
    for (size_t i = 0; i < found.size(); ++i) {
        const auto& entry = *found[i];
        if (std::abs(entry.scale-first.scale) > 0.2f ||
            std::abs(entry.centre.x-first.centre.x-(placements[i].at.x-placements[0].at.x)*first.scale) > 2.f ||
            std::abs(entry.centre.y-first.centre.y-(placements[i].at.y-placements[0].at.y)*first.scale) > 2.f)
            return false;
        const Vec turnedX = turn({1.f,0.f},placements[i].rotation);
        const Vec turnedY = turn({0.f,1.f},placements[i].rotation);
        const Vec expectedUnitX{
            turnedX.x*first.unitX.x + turnedX.y*first.unitY.x,
            turnedX.x*first.unitX.y + turnedX.y*first.unitY.y
        };
        const Vec expectedUnitY{
            turnedY.x*first.unitX.x + turnedY.y*first.unitY.x,
            turnedY.x*first.unitX.y + turnedY.y*first.unitY.y
        };
        if (std::hypot(entry.unitX.x-expectedUnitX.x,entry.unitX.y-expectedUnitX.y) >
                first.scale*0.1f ||
            std::hypot(entry.unitY.x-expectedUnitY.x,entry.unitY.y-expectedUnitY.y) >
                first.scale*0.1f) {
            evidence += format("sprite axis mismatch: kind=%u rot=%u\n",
                               entry.kind,entry.rotation);
            return false;
        }
        std::string markerFailure;
        if (!checkMarkers(entry,first.scale*0.1f,&maxMarkerError,&markerFailure)) {
            evidence += format("sprite marker failure: kind=%u rot=%u %s\n",
                               entry.kind,entry.rotation,markerFailure.c_str());
            return false;
        }
        const Vec expectedBody{
            entry.centre.x + entry.unitX.x*2.f,
            entry.centre.y + entry.unitX.y*2.f
        };
        const float error = std::hypot(entry.bodyCentre.x-expectedBody.x,
                                       entry.bodyCentre.y-expectedBody.y);
        if (error > entry.scale*0.1f) {
            evidence += format("board body misalignment: kind=%u rot=%u error=%.2f cells "
                               "(body %.2f,%.2f expected %.2f,%.2f)\n",
                               entry.kind,entry.rotation,error/entry.scale,
                               entry.bodyCentre.x,entry.bodyCentre.y,
                               expectedBody.x,expectedBody.y);
            return false;
        }
        maxBodyError = std::max(maxBodyError,error/entry.scale);
    }
    evidence += format("board sprites: odd 220x100 and even 240x100 canvases; "
                       "body and 12 markers aligned in four rotations; "
                       "max body error=%.3f cells, max marker error=%.3f cells, "
                       "tolerance=0.100 cells (2 source pixels at 20 px/cell)\n",
                       maxBodyError,maxMarkerError);
    return true;
}

std::string checkBoard(const TCBoardApiV6& board,const TCGameHandle& current) {
    TCGameHandle components[16]{}, wires[24]{};
    TCBoardObjectBuffersV1 buffers{};
    buffers.size = sizeof(buffers); buffers.version = TC_BOARD_OBJECT_SNAPSHOT_VERSION_1;
    buffers.components = components; buffers.component_capacity = std::size(components);
    buffers.wires = wires; buffers.wire_capacity = std::size(wires);
    TCBoardObjectSnapshotV1 snapshot{};
    snapshot.size = sizeof(snapshot);
    if (board.capture_objects(board.context,&current,&snapshot,sizeof(snapshot),&buffers) != TC_SNAPSHOT_OK)
        return "snapshot unavailable";
    const void* raw = nullptr;
    if (board.resolve(board.context,&current,&raw) != TC_HANDLE_OK) return "raw board unavailable";
    if (snapshot.component_written < std::size(placements) || snapshot.wire_written != std::size(wires))
        return format("expected all five test components and 24 wires; actual %llu/%llu",
                      static_cast<unsigned long long>(snapshot.component_written),
                      static_cast<unsigned long long>(snapshot.wire_written));

    for (const auto& expected : placements) {
        size_t index = 0;
        TCComponentInfoV1 info{};
        info.size = sizeof(info);
        for (; index < snapshot.component_written; ++index) {
            if (board.read_component(board.context,components+index,&info,sizeof(info)) != TC_SNAPSHOT_OK)
                return "component unreadable";
            if (info.x == expected.at.x && info.y == expected.at.y) break;
        }
        if (index == snapshot.component_written || info.kind != expected.kind || info.rotation != expected.rotation)
            return format("kind/rotation mismatch at %d,%d: kind=%u rot=%u",expected.at.x,expected.at.y,
                          info.kind,info.rotation);
        seededIds.insert(info.id);
        if (expected.kind == placements[0].kind && expected.at.x == placements[0].at.x &&
            expected.at.y == placements[0].at.y && expected.rotation == placements[0].rotation) {
        }
        TCPinInfoV1 entries[6]{};
        TCComponentPinBuffersV1 pinBuffer{};
        pinBuffer.size = sizeof(pinBuffer); pinBuffer.version = TC_COMPONENT_PINS_VERSION_1;
        pinBuffer.pins = entries; pinBuffer.pin_capacity = std::size(entries);
        TCComponentPinsV1 shape{};
        shape.size = sizeof(shape);
        if (board.read_component_pins(board.context,components+index,&shape,sizeof(shape),&pinBuffer) != TC_SNAPSHOT_OK ||
            shape.input_count != 4 || shape.output_count != 2 || shape.pin_written != 6)
            return "prototype pin count mismatch";
        for (size_t p = 0; p < std::size(pins); ++p)
            if (entries[p].x != pins[p].x || entries[p].y != pins[p].y || entries[p].bits != 1 ||
                entries[p].direction != (p < 4 ? TC_PIN_INPUT : TC_PIN_OUTPUT))
                return format("prototype pin %u mismatch",static_cast<unsigned>(p));
        for (int y = -2; y <= 2; ++y) {
            for (int x = 0; x <= 5; ++x) {
                const Point offset = rotate({x,y}, info.rotation);
                const auto key = uint32_t(uint16_t(info.x+offset.x)) |
                    (uint32_t(uint16_t(info.y+offset.y)) << 16);
                const bool expectedHit = x < 5 && y >= -1 && y <= 1;
                const auto actual = hit(const_cast<void*>(raw),static_cast<int32_t>(key));
                if ((actual == static_cast<int64_t>(index)) != expectedHit)
                    return format("native hit map differs at kind=%u rotation=%u local=(%d,%d) index=%u actual=%lld",
                                  info.kind,info.rotation,x,y,static_cast<unsigned>(index),static_cast<long long>(actual));
            }
        }
        if (info.kind == 125) {
            std::array<bool,std::size(pins)> attached{};
            for (size_t i = 0; i < snapshot.wire_written; ++i) {
                TCWireEndsV1 ends{};
                ends.size = sizeof(ends);
                if (tc::readWireEnds(&board,wires+i,&ends) != TC_SNAPSHOT_OK) return "wire ends unreadable";
                for (const auto& end : ends.ends) {
                    if (!(end.flags & TC_WIRE_END_HAS_COMPONENT)) continue;
                    const size_t pin = (end.direction == TC_PIN_INPUT ? 0 : 4) + end.pin_index;
                    if (pin >= std::size(pins)) continue;
                    const auto offset = rotate(pins[pin],info.rotation);
                    TCComponentInfoV1 wired{};
                    wired.size = sizeof(wired);
                    if (end.x == info.x+offset.x && end.y == info.y+offset.y &&
                        board.read_component(board.context,&end.component,&wired,sizeof(wired)) == TC_SNAPSHOT_OK &&
                        wired.id == info.id) attached[pin] = true;
                }
            }
            for (size_t pin = 0; pin < attached.size(); ++pin)
                if (!attached[pin]) return format("wire not attached at pin %u for rotation %u",
                                                static_cast<unsigned>(pin),info.rotation);
        }
        evidence += format("kind=%u x=%d y=%d rot=%u id=%llu\n",info.kind,info.x,info.y,info.rotation,
                           static_cast<unsigned long long>(info.id));
    }
    return {};
}

void appearanceFrame(void*,const TCFrame*) {
    if (done) return;
    if (!spritesVerified) spritesVerified = checkDrawings();
    if (spritesVerified && verifiedDrawings.empty()) verifiedDrawings = drawings;
    if (previewStage > 6 && !previewSeen) {
        Vec targetScreen{};
        if (getIo) {
            void* io=getIo();
            Vec display{};
            std::memcpy(&display,static_cast<const unsigned char*>(io)+8,sizeof(display));
            targetScreen={display.x*0.70f,display.y*0.72f};
        }
        for (const auto& drawn : drawings) {
            const bool onBoard = std::any_of(verifiedDrawings.begin(),verifiedDrawings.end(),
                [&](const Draw& board) {
                    return board.kind == drawn.kind &&
                        std::hypot(board.centre.x-drawn.centre.x,
                                   board.centre.y-drawn.centre.y) < 2.f;
                });
            if (onBoard) continue;
            if (std::hypot(drawn.centre.x-targetScreen.x,
                           drawn.centre.y-targetScreen.y) > 200.f) continue;
            const Vec expectedBody{
                drawn.centre.x + drawn.unitX.x*2.f,
                drawn.centre.y + drawn.unitX.y*2.f
            };
            const float error = std::hypot(drawn.bodyCentre.x-expectedBody.x,
                                           drawn.bodyCentre.y-expectedBody.y);
            if (error > drawn.scale*0.1f) {
                result(format("FAIL placement preview misalignment: kind=%u error=%.2f cells\n",
                              drawn.kind,error/drawn.scale));
                return;
            }
            float markerError = 0.f;
            std::string markerFailure;
            if (!checkMarkers(drawn,drawn.scale*0.1f,&markerError,&markerFailure)) {
                result(format("FAIL placement preview marker %s: kind=%u\n",
                              markerFailure.c_str(),drawn.kind));
                return;
            }
            previewDraw = drawn;
            previewSeen = true;
            evidence += format("placement preview: kind=%u body and markers matched the shared transform\n",
                               drawn.kind);
            if (!captureFrame("preview.bmp"))
                logLine("appearance: preview screenshot unavailable");
            logLine(format("appearance: placement preview observed kind=%u at %.1f,%.1f",
                           drawn.kind,drawn.centre.x,drawn.centre.y));
            break;
        }
    }
    if (previewStage >= 10001 && !handPlacedDraw) {
        Vec targetScreen{};
        if (getIo) {
            void* io=getIo();
            Vec display{};
            std::memcpy(&display,static_cast<const unsigned char*>(io)+8,sizeof(display));
            targetScreen={display.x*0.70f,display.y*0.72f};
        }
        for (const auto& drawn : drawings) {
            const bool original = std::any_of(verifiedDrawings.begin(),verifiedDrawings.end(),
                [&](const Draw& board) {
                    return board.kind == drawn.kind &&
                        std::hypot(board.centre.x-drawn.centre.x,
                                   board.centre.y-drawn.centre.y) < 2.f;
                });
            if (!original && std::hypot(drawn.centre.x-targetScreen.x,
                                        drawn.centre.y-targetScreen.y) <= 200.f) {
                handPlacedDraw = drawn;
                logLine(format("appearance: hand-placed component visible kind=%u at %.1f,%.1f",
                               drawn.kind,drawn.centre.x,drawn.centre.y));
                break;
            }
        }
    }
    drawings.clear();
    if (!sim_model) return;
    if (!loadedLevel) {
        using Load = void(*)(void*,const tc::TCNimString*);
        const auto load = reinterpret_cast<Load>(host->resolve_symbol(host->context,"load_level__modelZutilities_u7740"));
        if (!load) { result("FAIL appearance level entry unavailable"); return; }
        static struct { uint64_t flags; char text[10]; } level{(uint64_t{1}<<62)|9,"bit_adder"};
        const tc::TCNimString name{9,&level};
        loadedLevel = true;
        load(sim_model,&name);
        return;
    }
    const auto* loaded = static_cast<const tc::TCNimString*>(host->resolve_alias(host->context,"level.loaded"));
    if (!loaded || loaded->length != 9 || !loaded->data ||
        std::memcmp(static_cast<const char*>(loaded->data)+8,"bit_adder",9) != 0) return;
    if (++levelFrames < 30) return;
    drivePalette();
    if (paletteStep >= 5 && menuSettleFrames < 60) ++menuSettleFrames;
    drivePreview();
    driveSelection();
    if (levelFrames == 300 && (!spritesVerified || !previewSeen || !selectionSeen)) {
        const char* status = !spritesVerified || !previewSeen
            ? "FAIL declarative board sprite geometry"
            : "BLOCKED declarative board selection verification";
        result(format("%s (sprites=%u preview=%u selection=%u)\n",
                      status,spritesVerified?1u:0u,previewSeen?1u:0u,selectionSeen?1u:0u) + evidence);
        return;
    }
    TCBoardApiV6 board{};
    TCGameHandle current{};
    if (tc::boardService(host,&board) != TC_SERVICE_OK || board.get_current(board.context,&current) != TC_HANDLE_OK)
        return;
    TCCommandApiV2 commands{};
    if (tc::queryService(host,TC_SERVICE_COMMANDS,TC_COMMAND_API_VERSION_2,&commands) != TC_SERVICE_OK) {
        result("FAIL appearance commands unavailable"); return;
    }
    if (pending) {
        TCCommandStatusV1 status{};
        status.size = sizeof(status);
        if (commands.get_status(commands.context,pending,&status,sizeof(status)) != TC_COMMAND_OK ||
            status.state == TC_COMMAND_STATE_QUEUED || status.state == TC_COMMAND_STATE_RUNNING) return;
        pending = 0;
        logLine(format("appearance: command %u state=%u code=%d",static_cast<unsigned>(submitted),status.state,status.result));
        if (status.state != TC_COMMAND_STATE_SUCCEEDED || status.result != TC_COMMAND_OK) {
            result(format("FAIL appearance command %u state=%u code=%d",static_cast<unsigned>(submitted),status.state,status.result)); return;
        }
    }
    if (!reopening && submitted < std::size(placements)) {
        const auto& item = placements[submitted++];
        TCCommandV2 command{};
        command.size = sizeof(command); command.type = TC_COMMAND_BOARD_PLACE_COMPONENT;
        command.subject = current; command.kind = item.kind; command.rotation = item.rotation;
        command.x = item.at.x; command.y = item.at.y;
        if (commands.submit(commands.context,&command,&pending) != TC_COMMAND_OK) result("FAIL appearance placement submit");
        return;
    }
    if (!refreshed) { recompile(); refreshed = true; return; }
    if (!checked) {
        if (const auto error = checkBoard(board,current); !error.empty()) {
            result("FAIL appearance " + error); return;
        }
        checked = true;
        if (!reopening) {
            TCCommandV2 command{};
            command.size = sizeof(command); command.type = TC_COMMAND_SAVE; command.subject = current;
            if (commands.submit(commands.context,&command,&pending) != TC_COMMAND_OK) result("FAIL appearance save submit");
            return;
        }
    }
    if (menuSeen && spritesVerified && previewSeen && selectionSeen && menuSettleFrames >= 60) {
        evidence += format("placement preview: kind=%u uses the same centred canvas transform\n",
                           previewDraw ? previewDraw->kind : 0u);
        evidence += "selection: game selected-set accepted a click on the rendered body\n";
        evidence += "menu tree: both kinds present; their resources are requested through the game's captured-path query\n";
        result("PASS declarative board appearance");
    }
}

} // namespace

extern "C" TC_MOD_EXPORT int tc_mod_load(const TCHost* h, TCPlugin* plugin) {
    const auto* phase = std::getenv("TC_APPEARANCE_REOPEN");
    reopening = phase && std::strcmp(phase,"1") == 0;
    hit = reinterpret_cast<Hit>(h->resolve_symbol(h->context,"get_component_id__presenterZutilitiesZhelper95functions_u2052"));
    if (!hit) return 1;
    if (!selectionModel.load(h)) return 2;
    void* original = nullptr;
    auto* target = h->engine_proc(h->context,"ImDrawList_AddImageQuad");
    if (!target || h->create_hook(h->context,target,reinterpret_cast<void*>(&draw),&original) != 0) return 3;
    drawOriginal = reinterpret_cast<Image>(original);
    target = h->resolve_symbol(h->context,"reload_component_menu__presenterZutilities_u14192");
    if (!target || h->create_hook(h->context,target,reinterpret_cast<void*>(&reloadMenu),&original) != 0) return 4;
    reloadOriginal = reinterpret_cast<ReloadMenu>(original);
    getIo = reinterpret_cast<GetIo>(h->engine_proc(h->context,"igGetIO"));
    addMousePosition = reinterpret_cast<MousePosition>(
        h->engine_proc(h->context,"ImGuiIO_AddMousePosEvent"));
    addMouseButton = reinterpret_cast<MouseButton>(
        h->engine_proc(h->context,"ImGuiIO_AddMouseButtonEvent"));
    const auto status = run_kind_oracle(h,plugin);
    if (!status) plugin->on_frame = &appearanceFrame;
    return status;
}
