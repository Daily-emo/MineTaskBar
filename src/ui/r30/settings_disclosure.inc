// A disclosure has a passive header, an independent arrow button and a
// clipped drawer. The drawer and the HWND share the same animation clock.
    struct Disclosure {
        C::Grid header{nullptr};
        C::Button arrow{nullptr};
        C::Canvas drawer{nullptr};
        C::StackPanel body{nullptr};
        M::RectangleGeometry clip{nullptr};
        M::RotateTransform turn{nullptr};
        std::function<void(bool)> changed;
        bool open{};
        double shown{},from{},goal{},natural{},startAngle{},goalAngle{};

        bool IsExpanded() const noexcept {return open;}
        void IsExpanded(bool value){
            if(value==open)return;
            open=value;
            if(open)drawer.Visibility(X::Visibility::Visible);
            else if(!shown)drawer.Visibility(X::Visibility::Collapsed);
            drawer.IsHitTestVisible(open);
            if(changed)changed(open);
        }
        // Canvas contributes only the visible slice to the enclosing card.
        // Its child is measured at its final width, never at a squeezed height.
        bool Measure(){
            if(!drawer)return false;
            const double width=header.ActualWidth();
            if(open&&width>0){
                if(body.Width()!=width)body.Width(width);
                body.Measure({float(width),std::numeric_limits<float>::infinity()});
                natural=std::ceil(body.DesiredSize().Height);
            }
            const double target=open?natural:0;
            const double angle=open?180:0;
            const bool different=target!=goal||angle!=goalAngle;
            goal=target;goalAngle=angle;
            if(width>0&&clip.Rect().Width!=float(width))
                clip.Rect({0,0,float(width),float(shown)});
            return different;
        }
        void Start(){
            from=shown;
            startAngle=turn.Angle();
        }
        void Apply(double progress){
            if(!drawer)return;
            const double value=progress>=1?goal:std::round(from+(goal-from)*progress);
            if(value!=shown){
                shown=value;
                drawer.Height(value);
                clip.Rect({0,0,float(header.ActualWidth()),float(value)});
                C::Canvas::SetTop(body,value-natural);
            }
            if(startAngle!=goalAngle)turn.Angle(startAngle+(goalAngle-startAngle)*progress);
            if(progress>=1&&!open)drawer.Visibility(X::Visibility::Collapsed);
        }
    };
