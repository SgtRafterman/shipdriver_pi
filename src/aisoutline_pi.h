// AIS Outline plugin for OpenCPN
// Draws a true-scale ship outline for every AIS target that has
// reported its dimensions (A/B/C/D), oriented by true heading.
#pragma once

#include <wx/wx.h>

#include <cmath>

#include "ais_static.h"
#include "ocpn_plugin.h"

#define PLUGIN_VERSION_MAJOR 0
#define PLUGIN_VERSION_MINOR 1

class aisoutline_pi : public opencpn_plugin_116 {
public:
  explicit aisoutline_pi(void* ppimgr);
  ~aisoutline_pi() override;

  int Init() override;
  bool DeInit() override;

  int GetAPIVersionMajor() override;
  int GetAPIVersionMinor() override;
  int GetPlugInVersionMajor() override;
  int GetPlugInVersionMinor() override;
  wxBitmap* GetPlugInBitmap() override;
  wxString GetCommonName() override;
  wxString GetShortDescription() override;
  wxString GetLongDescription() override;

  void SetNMEASentence(wxString& sentence) override;
  void SetAISSentence(wxString& sentence) override;
  void SetPositionFixEx(PlugIn_Position_Fix_Ex& pfix) override;

  bool RenderOverlayMultiCanvas(wxDC& dc, PlugIn_ViewPort* vp,
                                int canvasIndex) override;
  bool RenderGLOverlayMultiCanvas(wxGLContext* pcontext, PlugIn_ViewPort* vp,
                                  int canvasIndex) override;

private:
  struct ScreenShip {
    std::vector<wxPoint> pts;
    bool own = false;
  };
  std::vector<ScreenShip> CollectShips(PlugIn_ViewPort* vp);
  bool AddShip(PlugIn_ViewPort* vp, double lat, double lon, double hdg,
               double cog, double sog, const ShipDims& d, bool own,
               std::vector<ScreenShip>& out);
  void LoadConfig();

  AisStaticDecoder m_decoder;
  wxBitmap* m_bitmap = nullptr;

  // Own ship state from OpenCPN's navigation data
  bool m_haveFix = false;
  double m_ownLat = 0, m_ownLon = 0, m_ownCog = NAN, m_ownSog = NAN,
         m_ownHdt = NAN;
  wxDateTime m_fixTime;
  bool m_drawOwnShip = true;
  wxColour m_ownColour = wxColour(30, 100, 220);

  // Settings (opencpn.conf, section /PlugIns/AisOutline)
  int m_minPixelLength = 12;  // only draw when ship is at least this long
  double m_minSogForCog = 0.5;  // use COG as heading fallback above this
  wxColour m_lineColour = wxColour(220, 30, 30);
  int m_fillAlpha = 70;
  int m_lineWidth = 2;
};
