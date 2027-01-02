//=============================================================================
//  MuseScore
//  Music Composition & Notation
//
//  Copyright (C) 2002-2011 Werner Schweer
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License version 2
//  as published by the Free Software Foundation and appearing in
//  the file LICENCE.GPL
//=============================================================================

#ifndef __TRILL_H__
#define __TRILL_H__

#include "line.h"

#include "playbackenvelope.h"

namespace Ms {

class Trill;
class Accidental;

//---------------------------------------------------------
//   @@ TrillSegment
//---------------------------------------------------------

class TrillSegment final : public LineSegment {
      std::vector<SymId> _symbols;

      void symbolLine(SymId start, SymId fill);
      void symbolLine(SymId start, SymId fill, SymId end);
      Sid getPropertyStyle(Pid) const override;

   protected:
   public:
      TrillSegment(Spanner* sp, Score* s) : LineSegment(sp, s, ElementFlag::MOVABLE | ElementFlag::ON_STAFF)      {}
      TrillSegment(Score* s) : LineSegment(s, ElementFlag::MOVABLE | ElementFlag::ON_STAFF)      {}

      Trill* trill() const                      { return (Trill*)spanner(); }
      ElementType type() const override         { return ElementType::TRILL_SEGMENT; }
      TrillSegment* clone() const override      { return new TrillSegment(*this); }
      void draw(QPainter*) const override;
      bool acceptDrop(EditData&) const override;
      Element* drop(EditData&) override;
      void layout() override;

      Element* propertyDelegate(Pid) override;

      void add(Element*) override;
      void remove(Element*) override;
      void scanElements(void* data, void (*func)(void*, Element*), bool all) override;
      Shape shape() const override;

      std::vector<SymId> symbols() const           { return _symbols; }
      void setSymbols(const std::vector<SymId>& s) { _symbols = s; }
      };

//---------------------------------------------------------
//   @@ Trill
//   @P trillType  enum (Trill.DOWNPRALL_LINE, .PRALLPRALL_LINE, .PURE_LINE, .TRILL_LINE, .UPPRALL_LINE)
//---------------------------------------------------------

class Trill final : public SLine {
      PlaybackEnvelope _envelope{true};
      Sid getPropertyStyle(Pid) const override;

   public:
      enum class Type : char {
            TRILL_LINE, UPPRALL_LINE, DOWNPRALL_LINE, PRALLPRALL_LINE,
            };

      struct Performance {
            int voice = -1;       // inherit the bound voice
            int source = 0;       // highest, lowest, or a written MIDI pitch
            int pitch = 60;
            int target = 0;       // diatonic up, +1, +2, down, chromatic offset or absolute MIDI
            int interval = 2;
            int auxiliary = 62;
            bool auxiliaryFirst = false;
            int rate = 0;         // 0 uses native ornament rhythm; otherwise attacks/second
            int slope = 0;        // -1 slow down, 0 steady, +1 accelerate
            QString text() const;
            };
      const Performance& performance() const { return _performance; }
      int auxiliaryPitch(Note*) const;
      int playbackTrack() const { return _performance.voice < 0 ? track() : staffIdx() * VOICES + _performance.voice; }
      void changePerformance(const Performance&);
      void swapPerformance(Performance&);

   private:
      Performance _performance;
      Type _trillType;
      Accidental* _accidental;
      MScore::OrnamentStyle _ornamentStyle; // for use in ornaments such as trill
      bool _playArticulation;

   public:
      const PlaybackEnvelope& playbackEnvelope() const { return _envelope; }
      void applyEnvelopePreset(int mode) {
            const auto values=PlaybackEnvelope::preset(mode,true);
            for (auto i=values.cbegin();i!=values.cend();++i) _envelope.setProperty(i.key(),i.value());
            }
      Trill(Score* s);
      ~Trill();

      Trill* clone() const override;
      ElementType type() const override { return ElementType::TRILL; }

      void layout() override;
      LineSegment* createLineSegment() override;
      void add(Element*) override;
      void remove(Element*) override;
      void write(XmlWriter&) const override;
      void read(XmlReader&) override;

      void setTrillType(const QString& s);
      void setTrillType(Type tt)          { _trillType = tt; }
      Type trillType() const              { return _trillType; }
      void setOrnamentStyle(MScore::OrnamentStyle val) { _ornamentStyle = val;}
      MScore::OrnamentStyle ornamentStyle() const { return _ornamentStyle;}
      void setPlayArticulation(bool val)  { _playArticulation = val;}
      bool playArticulation() const       { return _playArticulation; }
      static QString type2name(Trill::Type t);
      QString trillTypeName() const;
      QString trillTypeUserName() const;
      Accidental* accidental() const      { return _accidental; }
      void setAccidental(Accidental* a)   { _accidental = a; }

      Segment* segment() const          { return (Segment*)parent(); }
      void scanElements(void* data, void (*func)(void*, Element*), bool all=true) override;

      QVariant getProperty(Pid propertyId) const override;
      bool setProperty(Pid propertyId, const QVariant&) override;
      QVariant propertyDefault(Pid) const override;
      Pid propertyId(const QStringRef& xmlName) const override;

      QString accessibleInfo() const override;
      };

struct TrillTableItem {
      Trill::Type type;
      const char* name;
      QString userName;
      };

extern const TrillTableItem trillTable[];
extern int trillTableSize();

}     // namespace Ms

Q_DECLARE_METATYPE(Ms::Trill::Type);

#endif

