using System;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;

namespace Parasite.Launcher.UI
{
    /// <summary>
    /// Behind every page (the ParasiteGames Launcher's Blackthorn look, without pictures): ink, a red glow from below,
    /// two layers of smoke drifting along the floor, veins creeping in from the bottom corners, and a vignette.
    /// <see cref="SetStrength"/> tones it down behind busy pages; Reduce motion stills it.
    /// </summary>
    public class Backdrop : Grid
    {
        readonly Rectangle smokeBack, smokeFront, glow;
        readonly Image veinsL, veinsR;
        readonly Grid fx = new Grid();
        bool moving;

        static BitmapImage Img(string name)
        {
            var b = new BitmapImage();
            b.BeginInit();
            b.UriSource = new Uri("pack://application:,,,/Assets/" + name);
            b.CacheOption = BitmapCacheOption.OnLoad;
            b.EndInit();
            b.Freeze();
            return b;
        }

        static Image Veins(string file, HorizontalAlignment h, VerticalAlignment v, Thickness m) => new Image
        {
            Source = Img(file), Width = 780, Height = 780, HorizontalAlignment = h, VerticalAlignment = v, Margin = m,
            Opacity = 0.5, IsHitTestVisible = false, RenderTransformOrigin = h == HorizontalAlignment.Left ? new Point(0, 1) : new Point(1, 0),
            RenderTransform = new ScaleTransform(1, 1),
            OpacityMask = new LinearGradientBrush(new GradientStopCollection
            {
                new GradientStop(Colors.White, 0), new GradientStop(Colors.White, 0.55), new GradientStop(Colors.Transparent, 1.0),
            }, h == HorizontalAlignment.Left ? new Point(0, 1) : new Point(1, 0), h == HorizontalAlignment.Left ? new Point(1, 0) : new Point(0, 1)),
        };

        static Rectangle Smoke(string file, double opacity)
        {
            var brush = new ImageBrush(Img(file))
            {
                TileMode = TileMode.Tile, Stretch = Stretch.Fill, ViewportUnits = BrushMappingMode.Absolute,
                Viewport = new Rect(0, 0, 1280, 520), AlignmentY = AlignmentY.Bottom,
            };
            // The pictures' top rows aren't fully clear, so the strip fades in from its top edge.
            var fade = new LinearGradientBrush(new GradientStopCollection { new GradientStop(Colors.Transparent, 0), new GradientStop(Colors.White, 0.35) }, 90);
            return new Rectangle { Fill = brush, Height = 520, VerticalAlignment = VerticalAlignment.Bottom, Opacity = opacity, IsHitTestVisible = false, OpacityMask = fade };
        }

        public Backdrop()
        {
            ClipToBounds = true;
            IsHitTestVisible = false;
            Background = Ui.B(Ui.Ink);

            glow = new Rectangle
            {
                Fill = new RadialGradientBrush
                {
                    Center = new Point(0.5, 1.15), GradientOrigin = new Point(0.5, 1.15), RadiusX = 0.75, RadiusY = 0.7,
                    GradientStops = { new GradientStop(Color.FromArgb(0x55, 0x8A, 0x10, 0x0E), 0), new GradientStop(Color.FromArgb(0, 0x8A, 0x10, 0x0E), 1) },
                },
            };
            fx.Children.Add(glow);

            smokeBack = Smoke("smoke_back.png", 0.5);
            smokeFront = Smoke("smoke_front.png", 0.7);
            fx.Children.Add(smokeBack);

            // Veins from the bottom-left and top-right corners (as in the ParasiteGames Launcher), with a soft-edged mask
            // from the corner outwards so their edges never show.
            veinsL = Veins("veins_left.png", HorizontalAlignment.Left, VerticalAlignment.Bottom, new Thickness(-150, 0, 0, -120));
            veinsR = Veins("veins_right.png", HorizontalAlignment.Right, VerticalAlignment.Top, new Thickness(0, -170, -170, 0));
            fx.Children.Add(veinsL);
            fx.Children.Add(veinsR);
            fx.Children.Add(smokeFront);
            Children.Add(fx);

            // Darker top (under the top bar) and the vignette.
            Children.Add(new Rectangle
            {
                Fill = new LinearGradientBrush(Color.FromArgb(0xD9, 0x0B, 0x08, 0x09), Color.FromArgb(0, 0x0B, 0x08, 0x09), 90),
                Height = 220, VerticalAlignment = VerticalAlignment.Top,
            });
            Children.Add(new Rectangle
            {
                Fill = new RadialGradientBrush
                {
                    RadiusX = 0.75, RadiusY = 0.8,
                    GradientStops = { new GradientStop(Color.FromArgb(0, 0, 0, 0), 0.55), new GradientStop(Color.FromArgb(0xB0, 0, 0, 0), 1) },
                },
            });
        }

        /// <summary>1 = full (Home), lower = calmer behind lists.</summary>
        public void SetStrength(double s)
        {
            var target = Math.Max(0.15, Math.Min(1, s));
            if (Ui.Motion) fx.BeginAnimation(OpacityProperty, new DoubleAnimation(target, TimeSpan.FromMilliseconds(500)));
            else { fx.BeginAnimation(OpacityProperty, null); fx.Opacity = target; }
        }

        /// <summary>Starts or stops the drift and the veins' slow pulse.</summary>
        public void SetMotion(bool on)
        {
            if (on == moving) return;
            moving = on;
            var back = (ImageBrush)smokeBack.Fill;
            var front = (ImageBrush)smokeFront.Fill;
            if (!on)
            {
                back.BeginAnimation(TileBrush.ViewportProperty, null);
                front.BeginAnimation(TileBrush.ViewportProperty, null);
                veinsL.BeginAnimation(OpacityProperty, null);
                veinsR.BeginAnimation(OpacityProperty, null);
                ((ScaleTransform)veinsL.RenderTransform).BeginAnimation(ScaleTransform.ScaleXProperty, null);
                return;
            }
            back.BeginAnimation(TileBrush.ViewportProperty, new RectAnimation(new Rect(0, 0, 1280, 520), new Rect(-1280, 0, 1280, 520), TimeSpan.FromSeconds(95)) { RepeatBehavior = RepeatBehavior.Forever });
            front.BeginAnimation(TileBrush.ViewportProperty, new RectAnimation(new Rect(-1280, 0, 1280, 520), new Rect(0, 0, 1280, 520), TimeSpan.FromSeconds(70)) { RepeatBehavior = RepeatBehavior.Forever });
            var ease = new SineEase { EasingMode = EasingMode.EaseInOut };
            veinsL.BeginAnimation(OpacityProperty, new DoubleAnimation(0.35, 0.6, TimeSpan.FromSeconds(7)) { AutoReverse = true, RepeatBehavior = RepeatBehavior.Forever, EasingFunction = ease });
            veinsR.BeginAnimation(OpacityProperty, new DoubleAnimation(0.5, 0.3, TimeSpan.FromSeconds(9)) { AutoReverse = true, RepeatBehavior = RepeatBehavior.Forever, EasingFunction = ease });
            var creep = new DoubleAnimation(1.0, 1.06, TimeSpan.FromSeconds(11)) { AutoReverse = true, RepeatBehavior = RepeatBehavior.Forever, EasingFunction = ease };
            ((ScaleTransform)veinsL.RenderTransform).BeginAnimation(ScaleTransform.ScaleXProperty, creep);
            ((ScaleTransform)veinsL.RenderTransform).BeginAnimation(ScaleTransform.ScaleYProperty, creep);
        }
    }
}
