using System;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Security.Cryptography;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Media.Imaging;

// One compiled product and one embedded installer. No package paths, switches,
// credentials, or arbitrary URLs are accepted from the user or a web page.
internal sealed class Setup {
    readonly Window window;
    readonly Brush accent;
    bool busy, finished;
    readonly bool check;
    T Get<T>(string id) where T:FrameworkElement {return (T)window.FindName(id);}
    TextBlock Label(string id) {return Get<TextBlock>(id);}
    Button Button(string id) {return Get<Button>(id);}
    static Stream Resource(string name) {
        var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream(name);
        if(stream==null) throw new InvalidDataException();
        return stream;
    }
    static BitmapImage ImageFrom(string name) {
        using(var source=Resource(name)){
            var image=new BitmapImage();
            image.BeginInit();
            image.CacheOption=BitmapCacheOption.OnLoad;
            image.StreamSource=source;
            image.EndInit();
            image.Freeze();
            return image;
        }
    }
    Setup(bool test){
        check=test;
        using(var s=Resource("layout"))window=(Window)XamlReader.Load(s);
        accent=(Brush)new BrushConverter().ConvertFromString(Product.Accent);
        window.Resources["Accent"]=accent;
        window.Title=Product.Name+" Setup";
        window.Icon=ImageFrom("logo");
        Get<Image>("Logo").Source=window.Icon;
        Get<Image>("Wave").Source=ImageFrom("wave");
        Get<Image>("Brand").Source=ImageFrom("brand");
        Label("Publisher").Text=Product.Publisher;
        Label("Version").Text="Version "+Build.Version;
        Label("Heading").Text="Install "+Product.Name;
        Label("Summary").Text=Product.Description;
        Label("LocationTitle").Text=Product.LocationTitle;
        Label("Location").Text=Product.Location;
        Label("Extra").Text=Product.Extra;
        Label("Notes").Text=Product.Notes;
        Label("Hint").Text=Product.Hint;
        Step(0);
        if(test)return;
        var work=SystemParameters.WorkArea;
        double scale=Math.Min(1,Math.Min(work.Width/window.Width,work.Height/window.Height));
        window.Width*=scale;
        window.Height*=scale;
        window.MouseLeftButtonDown+=(s,e)=>{
            if(e.ButtonState==MouseButtonState.Pressed && e.GetPosition(window).Y<45)window.DragMove();
        };
        window.Closing+=(s,e)=>{if(busy)e.Cancel=true;};
        window.KeyDown+=(s,e)=>{if(e.Key==Key.Escape && !busy)window.Close();};
        Button("Minimize").Click+=(s,e)=>window.WindowState=WindowState.Minimized;
        Button("CloseButton").Click+=(s,e)=>window.Close();
        Button("Cancel").Click+=(s,e)=>window.Close();
        Button("Primary").Click+=async(s,e)=>{
            if(finished){window.Close();return;}
            if(busy)return;
            Working();
            try{
                int code=await Task.Run(()=>ProcessPackage());
                Complete(code);
            }catch(Exception){Complete(-1);}
        };
    }
    void Step(int selected){
        var row=Get<Panel>("Steps");
        row.Children.Clear();
        string[] names={"Setup","Install","Finish"};
        for(int i=0;i<names.Length;i++){
            var panel=new StackPanel();
            var badge=new Border {Width=32, Height=32, CornerRadius=new CornerRadius(16),
                Background=i<=selected?accent:new SolidColorBrush(Color.FromRgb(38,45,70)),
                Child=new TextBlock{Text=i<selected?"✓":(i+1).ToString(),
                    HorizontalAlignment=HorizontalAlignment.Center, VerticalAlignment=VerticalAlignment.Center,
                    Foreground=i<=selected?Brushes.Black:Brushes.White, FontSize=14}};
            panel.Children.Add(badge);
            panel.Children.Add(new TextBlock {Text=names[i], Margin=new Thickness(0,7,0,0),
                FontSize=14, HorizontalAlignment=HorizontalAlignment.Center,
                Foreground=i<=selected?Brushes.White:Brushes.LightSteelBlue});
            row.Children.Add(panel);
        }
    }
    void Working(){
        busy=true;
        Step(1);
        Button("CloseButton").IsEnabled=Button("Primary").IsEnabled=false;
        Button("Cancel").Visibility=Visibility.Collapsed;
        Button("Primary").Content="Installing…";
        Get<Border>("Option").Visibility=Visibility.Collapsed;
        Get<ProgressBar>("Progress").Visibility=Visibility.Visible;
        Label("Heading").Text="Installing "+Product.Name;
        Label("Summary").Text="Please wait while setup verifies the package and installs the app.";
        Label("Hint").Text="You can minimize this window while setup runs.";
    }
    void Complete(int code){
        busy=false;
        finished=code==0 || code==3010 || code==1641;
        Step(finished?2:1);
        Button("CloseButton").IsEnabled=Button("Primary").IsEnabled=true;
        Button("Cancel").Visibility=finished?Visibility.Collapsed:Visibility.Visible;
        Button("Primary").Content=finished?"Finish    ✓":"Retry    →";
        Get<ProgressBar>("Progress").Visibility=Visibility.Collapsed;
        Label("Heading").Text=finished?(code==0?"Setup complete":"Restart required"):"Setup incomplete";
        Label("Summary").Text=finished?(code==0?Product.Name+" "+Build.Version+" is installed.": "Windows needs to restart to finish setup. Save your work before restarting."):
            code==1618?"Another installation is in progress. Wait for it to finish and retry.":
            code==1602?"Installation was canceled. You can try again or close this window.":
            code==1638?"A different version is already installed. Check the installed version before retrying.":
            code==-3?"Close "+Product.Name+", including its tray icon if present, then retry setup.":
            code==-2?"Setup could not verify the installed version. Check Installed apps in Windows Settings.":
            code==-1?"The package could not be prepared or verified. Download a fresh copy from the official release.":
            "The installer could not confirm completion (code "+code+"). Close the app and try again.";
        Label("Hint").Text=finished?"Select Finish to close setup.":"If setup keeps failing, use the original installer from this release.";
        Label("Notes").Text=finished?Product.After:Product.Notes;
        if(!finished)Get<Border>("Option").Visibility=Visibility.Visible;
    }

    // Extract only to a new private per-user location. Verify the actual on-disk
    // bytes with the same read lock held until the child exits.
    int ProcessPackage(){
        if(!check){
            var running=Process.GetProcessesByName(Product.ProcessName);
            foreach(var instance in running)instance.Dispose();
            if(running.Length>0)return -3;
        }
        string root=check?Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location):
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
        if(String.IsNullOrWhiteSpace(root))throw new IOException();
        string folder=Path.Combine(root,"Setup-"+Guid.NewGuid().ToString("N"));
        string path=Path.Combine(folder,Package.FileName);
        Directory.CreateDirectory(folder);
        try{
            using(var input=Resource("payload"))
            using(var output=new FileStream(path,FileMode.CreateNew,FileAccess.Write,FileShare.None))
                input.CopyTo(output);
            using(var file=File.Open(path,FileMode.Open,FileAccess.Read,FileShare.Read))
            using(var sha=SHA256.Create()){
                string actual=BitConverter.ToString(sha.ComputeHash(file)).Replace("-","");
                if(!String.Equals(actual,Build.Hash,StringComparison.OrdinalIgnoreCase))throw new InvalidDataException();
                if(check)return 0;
                return Package.Run(path);
            }
        }finally{
            try{File.Delete(path);Directory.Delete(folder);}catch(IOException){}catch(UnauthorizedAccessException){}
        }
    }
    void Render(string name){
        var layout=(FrameworkElement)window.Content;
        var size=new Size(990,615);
        layout.Measure(size);layout.Arrange(new Rect(size));layout.UpdateLayout();
        var image=new RenderTargetBitmap(990,615,96,96,PixelFormats.Pbgra32);
        image.Render(layout);
        var png=new PngBitmapEncoder();
        png.Frames.Add(BitmapFrame.Create(image));
        using(var output=File.Create(name+".png"))png.Save(output);
    }
    [STAThread]
    static int Main(string[] args){
        bool check=args.Length==1 && args[0]=="--verify-package";
        if(args.Length!=0 && !check)return 2;
        try{
            var ui=new Setup(check);
            if(check){
                var dir=Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location);
                var prefix=Path.Combine(dir,"check-"+Build.Hash.Substring(0,10));
                ui.Render(prefix);
                if(ui.ProcessPackage()!=0)return 3;
                ui.Working();ui.Render(prefix+"-progress");
                ui.Complete(1618);ui.Render(prefix+"-retry");
                ui.Working();ui.Complete(0);ui.Render(prefix+"-finish");
                return 0;
            }
            ui.window.ShowDialog();
            return ui.finished?0:1;
        }catch(Exception e){
            if(check){Console.Error.WriteLine(e);return 4;}
            MessageBox.Show("Setup could not start. Use the original installer from this release.",Product.Name+" Setup");
            return 4;
        }
    }
}
