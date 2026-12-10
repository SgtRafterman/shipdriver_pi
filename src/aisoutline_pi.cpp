#include "aisoutline_pi.h"

#include <wx/fileconf.h>

#ifdef __WXMSW__
#include <windows.h>
#endif
#ifdef __WXOSX__
#include <OpenGL/gl.h>
#else
#include <GL/gl.h>
#endif

#include "ship_outline.h"

// ---- Plugin factory -------------------------------------------------------
extern "C" DECL_EXP opencpn_plugin* create_pi(void* ppimgr) {
  return new aisoutline_pi(ppimgr);
}
extern "C" DECL_EXP void destroy_pi(opencpn_plugin* p) { delete p; }

// ---- Lifecycle ------------------------------------------------------------
aisoutline_pi::aisoutline_pi(void* ppimgr) : opencpn_plugin_116(ppimgr) {}

aisoutline_pi::~aisoutline_pi() { delete m_bitmap; }

int aisoutline_pi::Init() {
  LoadConfig();
  m_bitmap = new wxBitmap(32, 32);
  return WANTS_NMEA_SENTENCES | WANTS_AIS_SENTENCES | WANTS_NMEA_EVENTS |
         WANTS_OVERLAY_CALLBACK | WANTS_OPENGL_OVERLAY_CALLBACK;
}

bool aisoutline_pi::DeInit() { return true; }

void aisoutline_pi::LoadConfig() {
  wxFileConfig* conf = GetOCPNConfigObject();
  if (!conf) return;
  conf->SetPath("/PlugIns/AisOutline");
  conf->Read("MinPixelLength", &m_minPixelLength, m_minPixelLength);
  conf->Read("MinSogForCog", &m_minSogForCog, m_minSogForCog);
  conf->Read("FillAlpha", &m_fillAlpha, m_fillAlpha);
  conf->Read("LineWidth", &m_lineWidth, m_lineWidth);
  conf->Read("DrawOwnShip", &m_drawOwnShip, m_drawOwnShip);
  wxString col;
  if (conf->Read("LineColour", &col)) m_lineColour.Set(col);
  if (conf->Read("OwnColour", &col)) m_ownColour.Set(col);
  conf->Write("DrawOwnShip", m_drawOwnShip);
  conf->Write("OwnColour", m_ownColour.GetAsString(wxC2S_HTML_SYNTAX));
  // Write back so the keys are visible/editable in opencpn.conf
  conf->Write("MinPixelLength", m_minPixelLength);
  conf->Write("MinSogForCog", m_minSogForCog);
  conf->Write("FillAlpha", m_fillAlpha);
  conf->Write("LineWidth", m_lineWidth);
  conf->Write("LineColour", m_lineColour.GetAsString(wxC2S_HTML_SYNTAX));
}

// ---- Metadata -------------------------------------------------------------
int aisoutline_pi::GetAPIVersionMajor() { return 1; }
int aisoutline_pi::GetAPIVersionMinor() { return 16; }
int aisoutline_pi::GetPlugInVersionMajor() { return PLUGIN_VERSION_MAJOR; }
int aisoutline_pi::GetPlugInVersionMinor() { return PLUGIN_VERSION_MINOR; }
wxBitmap* aisoutline_pi::GetPlugInBitmap() { return m_bitmap; }
wxString aisoutline_pi::GetCommonName() { return "AIS Outline"; }
wxString aisoutline_pi::GetShortDescription() {
  return "True-scale ship outlines for AIS targets";
}
wxString aisoutline_pi::GetLongDescription() {
  return "Draws a ship-shaped outline in real size for every AIS target that "
         "reports its dimensions (msg 5, 19, 24B), oriented by true heading "
         "(COG as fallback when moving). Outlines appear when zoomed in far "
         "enough for the ship to be visible at scale.";
}

// ---- Data input -----------------------------------------------------------
void aisoutline_pi::SetNMEASentence(wxString& sentence) {
  if (sentence.StartsWith("!AIVD") || sentence.StartsWith("\\"))
    m_decoder.Feed(std::string(sentence.mb_str()));
}

void aisoutline_pi::SetAISSentence(wxString& sentence) {
  m_decoder.Feed(std::string(sentence.mb_str()));
}

void aisoutline_pi::SetPositionFixEx(PlugIn_Position_Fix_Ex& pfix) {
  if (std::isnan(pfix.Lat) || std::isnan(pfix.Lon)) return;
  m_ownLat = pfix.Lat;
  m_ownLon = pfix.Lon;
  m_ownCog = pfix.Cog;
  m_ownSog = pfix.Sog;
  m_ownHdt = pfix.Hdt;
  m_fixTime = wxDateTime::Now();
  m_haveFix = true;
}

// ---- Geometry -------------------------------------------------------------
bool aisoutline_pi::AddShip(PlugIn_ViewPort* vp, double lat, double lon,
                            double hdgIn, double cog, double sog,
                            const ShipDims& d, bool own,
                            std::vector<ScreenShip>& out) {
  // Skip if too small on screen - OpenCPN's normal symbol is better.
  if (d.length() * vp->view_scale_ppm < m_minPixelLength) return false;

  double hdg;
  if (!std::isnan(hdgIn) && hdgIn >= 0 && hdgIn < 360)
    hdg = hdgIn;
  else if (!std::isnan(sog) && sog >= m_minSogForCog && !std::isnan(cog) &&
           cog >= 0 && cog < 360)
    hdg = cog;
  else
    return false;  // no reliable orientation

  // Cheap visibility check (ships are < 0.01 deg)
  if (lat < vp->lat_min - 0.02 || lat > vp->lat_max + 0.02 ||
      lon < vp->lon_min - 0.02 || lon > vp->lon_max + 0.02)
    return false;

  ScreenShip s;
  s.own = own;
  for (const LatLon& ll : BuildShipOutline(lat, lon, hdg, d)) {
    wxPoint p;
    GetCanvasPixLL(vp, &p, ll.lat, ll.lon);
    s.pts.push_back(p);
  }
  out.push_back(std::move(s));
  return true;
}

std::vector<aisoutline_pi::ScreenShip> aisoutline_pi::CollectShips(
    PlugIn_ViewPort* vp) {
  std::vector<ScreenShip> ships;
  if (!vp || vp->view_scale_ppm <= 0) return ships;

  ArrayOfPlugIn_AIS_Targets* targets = GetAISTargetArray();
  if (targets) {
    uint32_t ownMmsi = m_decoder.OwnMmsi();
    for (size_t i = 0; i < targets->GetCount(); ++i) {
      PlugIn_AIS_Target* t = targets->Item(i);
      if (!t || (uint32_t)t->MMSI == ownMmsi) continue;
      ShipDims d;
      if (!m_decoder.Get((uint32_t)t->MMSI, d)) continue;
      AddShip(vp, t->Lat, t->Lon, t->HDG, t->COG, t->SOG, d, false, ships);
    }
    WX_CLEAR_ARRAY(*targets);
    delete targets;
  }

  // Own ship: dimensions from our own transponder (!AIVDO),
  // position/heading from OpenCPN's GPS/heading data.
  ShipDims own;
  if (m_drawOwnShip && m_haveFix && m_decoder.GetOwn(own) &&
      (wxDateTime::Now() - m_fixTime).GetSeconds() < 30)
    AddShip(vp, m_ownLat, m_ownLon, m_ownHdt, m_ownCog, m_ownSog, own, true,
            ships);

  return ships;
}

// ---- Rendering: non-OpenGL ------------------------------------------------
bool aisoutline_pi::RenderOverlayMultiCanvas(wxDC& dc, PlugIn_ViewPort* vp,
                                             int /*canvasIndex*/) {
  auto ships = CollectShips(vp);
  if (ships.empty()) return false;

  for (auto& s : ships) {
    const wxColour& col = s.own ? m_ownColour : m_lineColour;
    dc.SetPen(wxPen(col, m_lineWidth));
    // wxDC (non-GC) has no alpha; use a hatched brush as a light fill.
    dc.SetBrush(wxBrush(col, wxBRUSHSTYLE_BDIAGONAL_HATCH));
    dc.DrawPolygon((int)s.pts.size(), s.pts.data());
  }
  return true;
}

// ---- Rendering: OpenGL ----------------------------------------------------
bool aisoutline_pi::RenderGLOverlayMultiCanvas(wxGLContext* /*pcontext*/,
                                               PlugIn_ViewPort* vp,
                                               int /*canvasIndex*/) {
  auto ships = CollectShips(vp);
  if (ships.empty()) return false;

  glPushAttrib(GL_ENABLE_BIT | GL_LINE_BIT | GL_CURRENT_BIT |
               GL_COLOR_BUFFER_BIT);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glEnable(GL_LINE_SMOOTH);
  glLineWidth((float)m_lineWidth);

  for (auto& s : ships) {
    const wxColour& col = s.own ? m_ownColour : m_lineColour;
    const float r = col.Red() / 255.f, g = col.Green() / 255.f,
                b = col.Blue() / 255.f;
    // Ship polygon is convex (stern rectangle + bow triangle), so a fan works.
    glColor4f(r, g, b, m_fillAlpha / 255.f);
    glBegin(GL_TRIANGLE_FAN);
    for (auto& p : s.pts) glVertex2i(p.x, p.y);
    glEnd();

    glColor4f(r, g, b, 1.f);
    glBegin(GL_LINE_LOOP);
    for (auto& p : s.pts) glVertex2i(p.x, p.y);
    glEnd();
  }

  glPopAttrib();
  return true;
}
