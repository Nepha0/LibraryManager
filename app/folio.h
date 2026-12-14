#pragma once
#include <QFrame>
#include <QPainter>
#include <QPainterPath>
#include <cmath>

// Shared landscape for the cover, library card and circulation desk.
class FolioLandscape final : public QFrame
{
public:
    explicit FolioLandscape(bool cover = false) : fullPage(cover) {}
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath edge;
        edge.addRoundedRect(rect(), 14, 14);
        p.setClipPath(edge);
        p.fillRect(rect(), QColor("#1C2B49"));
        const double scale = fullPage ? qMin(width()/520., height()/490.) : height()/205.;
        p.translate(width()-520*scale,height()-260*scale);
        p.scale(scale,scale);
        p.setPen(Qt::NoPen);
        const QColor paper("#F8E7C9"), coral("#EA795A"), blue("#547CB2"), ink("#1C2B49");
        auto arch = [&](int x,int y,int w,QColor fill) {
            p.setBrush(fill);
            p.drawEllipse(QRect(x,y,w,w));
            p.fillRect(x,y+w/2,w,260-y-w/2,fill);
        };
        arch(216,5,244,blue);
        arch(232,21,212,paper);
        p.setBrush(coral);
        p.drawEllipse(QPoint(333,102),45,45);
        for(int i=0;i<6;++i)
            p.fillRect(232,118+7*i,212,2,paper);
        p.fillRect(332,20,5,240,ink);
        p.fillRect(230,144,215,5,ink);
        for(int i=0;i<4;++i) {
            p.fillRect(359+i*33,162+i*18,170,18,ink);
            p.fillRect(359+i*33,162+i*18,170,2,blue);
        }
        // Staggered book spines and a leaning volume.
        const QColor spines[] = {blue,coral,paper,QColor("#86BEBE")};
        const int heights[] = {124,161,141,94,121,115,96};
        for(int i=0;i<7;++i) {
            p.save();
            p.translate(48+34*i,260);
            if(i==6) p.rotate(20);
            int h=heights[i];
            p.fillRect(0,-h,31,h,spines[i%4]);
            p.fillRect(4,-h+8,23,2,ink);
            p.fillRect(4,-h+13,23,1,ink);
            p.fillRect(5,-24,21,3,ink);
            p.restore();
        }
        p.setPen(QPen(paper,2));
        for(auto star : {QPoint(99,54),QPoint(180,91),QPoint(494,78)}) {
            p.drawLine(star-QPoint(0,9),star+QPoint(0,9));
            p.drawLine(star-QPoint(9,0),star+QPoint(9,0));
        }
    }
private:
    bool fullPage;
};
