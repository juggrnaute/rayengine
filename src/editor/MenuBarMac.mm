// RayEngine - the editor's menus in a Mac's own menu bar (MenuBarMac.h). GLFW makes the bar with the application's menu (Hide,
// Quit) and Window: those are kept, the editor's go between them and Help last, where Macs have it.
// Copyright (c) 2026 RayEngine contributors.

#include "editor/MenuBarMac.h"

#import <AppKit/AppKit.h>
#import <objc/runtime.h>

#include <cctype>
#include <cstdlib>

// The keys written beside the editor's items are only written. The window gets them as ever: the editor handles its own keys, and
// a text field its own copy, paste and undo, which a menu would take first.
@interface RayEditorMenu : NSMenu
@end
@implementation RayEditorMenu
- (BOOL)performKeyEquivalent:(NSEvent*)event
{
    (void)event;
    return NO;
}
@end

// The bar: keys for the application's and Window's menus (Quit, Hide, Minimize) work, the editor's aren't asked.
@interface RayMenuBar : NSMenu
@end
@implementation RayMenuBar
- (BOOL)performKeyEquivalent:(NSEvent*)event
{
    for (NSMenuItem* item in self.itemArray)
        if (item.submenu && ![item.submenu isKindOfClass:[RayEditorMenu class]] && [item.submenu performKeyEquivalent:event])
            return YES;
    return NO;
}
@end

@interface RayMenuChoice : NSObject
@property(nonatomic, copy) NSString* chosen;
- (void)choose:(id)sender;
- (void)about:(id)sender;
@end
@implementation RayMenuChoice
- (void)choose:(id)sender
{
    self.chosen = [(NSMenuItem*)sender representedObject];
}
- (void)about:(id)sender
{
    (void)sender;
    self.chosen = [NSString stringWithUTF8String:ray::menu::kAbout];
}
@end

namespace ray
{
    namespace
    {
        NSString* Text(const std::string& text)
        {
            NSString* read = [NSString stringWithUTF8String:text.c_str()];
            return read ? read : @"?";   // (nil: not UTF-8)
        }

        void SetKeys(NSMenuItem* item, const std::string& text)
        {
            const menu::Keys keys = menu::ReadKeys(text);
            NSString* key = nil;
            if (keys.key == "Delete")
            {
                const unichar backspace = 0x08;
                key = [NSString stringWithCharacters:&backspace length:1];
            }
            else if (keys.key.size() == 1)
                key = Text(std::string(1, char(std::tolower(static_cast<unsigned char>(keys.key[0])))));
            else if (keys.key.size() > 1 && keys.key[0] == 'F')
                if (const int number = std::atoi(keys.key.c_str() + 1); number >= 1 && number <= 20)
                {
                    const unichar function = unichar(NSF1FunctionKey + number - 1);
                    key = [NSString stringWithCharacters:&function length:1];
                }
            if (!key)
                return;
            item.keyEquivalent = key;
            item.keyEquivalentModifierMask = (keys.command ? NSEventModifierFlagCommand : 0) | (keys.control ? NSEventModifierFlagControl : 0)
                | (keys.option ? NSEventModifierFlagOption : 0) | (keys.shift ? NSEventModifierFlagShift : 0);
        }

        class MacBar final : public menu::TopBar
        {
        public:
            std::string TakeChosen() override
            {
                @autoreleasepool
                {
                    NSString* chosen = m_choice.chosen;
                    if (!chosen)
                        return {};
                    m_choice.chosen = nil;
                    return chosen.UTF8String;
                }
            }

            void Show(const std::vector<menu::Node>& menus) override
            {
                if (m_bar && menus == m_shown)
                    return;
                @autoreleasepool
                {
                    if (!m_bar)
                        MakeBar();
                    bool same = menus.size() == m_shown.size();
                    for (size_t i = 0; same && i < menus.size(); ++i)
                        same = menus[i].label == m_shown[i].label;
                    if (!same)
                        PlaceMenus(menus);
                    for (size_t i = 0; i < menus.size(); ++i)
                        if (!same || menus[i] != m_shown[i])
                        {
                            NSMenu* submenu = m_menus[i].submenu;
                            [submenu removeAllItems];
                            Fill(submenu, menus[i].children, menus[i].label + "\n");
                        }
                    m_shown = menus;
                }
            }

        private:
            void MakeBar()
            {
                m_choice = [[RayMenuChoice alloc] init];
                m_menus = [[NSMutableArray alloc] init];
                m_bar = [[RayMenuBar alloc] initWithTitle:@""];
                NSWindow.allowsAutomaticWindowTabbing = NO;   // (no Show Tab Bar put in View: the editor has one window)
                NSMenu* before = NSApp.mainMenu;
                while (before.numberOfItems > 0)
                {
                    NSMenuItem* item = [before itemAtIndex:0];
                    [before removeItemAtIndex:0];
                    [m_bar addItem:item];
                }
                if (m_bar.numberOfItems > 0)
                    for (NSMenuItem* item in [m_bar itemAtIndex:0].submenu.itemArray)
                        if (item.action && sel_isEqual(item.action, @selector(orderFrontStandardAboutPanel:)))
                        {
                            item.target = m_choice;
                            item.action = @selector(about:);
                        }
                NSApp.mainMenu = m_bar;
            }

            void PlaceMenus(const std::vector<menu::Node>& menus)
            {
                for (NSMenuItem* item in m_menus)
                    [m_bar removeItem:item];
                [m_menus removeAllObjects];
                NSInteger at = m_bar.numberOfItems > 0 ? 1 : 0;   // (after the application's)
                for (const menu::Node& node : menus)
                {
                    NSString* title = Text(menu::Shown(node.label));
                    NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:title action:nullptr keyEquivalent:@""];
                    RayEditorMenu* submenu = [[RayEditorMenu alloc] initWithTitle:title];
                    submenu.autoenablesItems = NO;
                    item.submenu = submenu;
                    const bool help = node.label == "Help";
                    if (help)
                        [m_bar addItem:item];
                    else
                        [m_bar insertItem:item atIndex:at++];
                    [m_menus addObject:item];
                    if (help)
                        NSApp.helpMenu = submenu;   // (the system's search of the menus, at its top)
                }
            }

            void Fill(NSMenu* into, const std::vector<menu::Node>& nodes, const std::string& path)
            {
                for (const menu::Node& node : nodes)
                {
                    if (node.kind == menu::Node::Kind::Line)
                    {
                        [into addItem:[NSMenuItem separatorItem]];
                        continue;
                    }
                    NSString* title = Text(menu::Shown(node.label));
                    NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:title action:nullptr keyEquivalent:@""];
                    item.enabled = node.enabled && node.kind != menu::Node::Kind::Heading;
                    if (!node.tip.empty())
                        item.toolTip = Text(node.tip);
                    if (node.kind == menu::Node::Kind::Menu)
                    {
                        RayEditorMenu* submenu = [[RayEditorMenu alloc] initWithTitle:title];
                        submenu.autoenablesItems = NO;
                        Fill(submenu, node.children, path + node.label + "\n");
                        item.submenu = submenu;
                    }
                    else if (node.kind == menu::Node::Kind::Item)
                    {
                        item.target = m_choice;
                        item.action = @selector(choose:);
                        item.representedObject = Text(path + node.label);
                        item.state = node.checked ? NSControlStateValueOn : NSControlStateValueOff;
                        SetKeys(item, node.keys);
                    }
                    [into addItem:item];
                }
            }

            RayMenuChoice* m_choice = nil;
            RayMenuBar* m_bar = nil;
            NSMutableArray<NSMenuItem*>* m_menus = nil;   // the editor's, as `m_shown`
            std::vector<menu::Node> m_shown;
        };
    }

    menu::TopBar& MacMenuBar()
    {
        static MacBar* const bar = new MacBar;   // (never freed: the system may hold its menus to the very end)
        return *bar;
    }
}
