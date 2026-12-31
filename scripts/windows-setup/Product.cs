internal static class Product {
    internal const string Name=Build.DisplayName, Publisher="Critical Error Computing", Accent="#5DE6D9";
    internal const string ProcessName="cec-support";
    internal const string Description="Request remote help from a technician and choose when to allow access to your computer.";
    internal const string LocationTitle="Default folder for this Windows account";
    internal const string Location=@"%LOCALAPPDATA%\"+Build.Name;
    internal const string Extra="Includes the Visual C++ runtime and support service.";
    internal const string Notes="Windows may ask for administrator approval to enable the privileged service. Installing the app does not authorize a support session.";
    internal const string Hint="Close "+Name+" and end active sessions before installing.";
    internal const string After="Open "+Build.Name+" from the Start menu to check the support service. Setup does not authorize a support session.";
}
