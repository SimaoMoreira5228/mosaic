import MosaicCore.Proofs.StmtLet
import MosaicCore.Proofs.StmtCond
import MosaicCore.Proofs.StateKeys

namespace MosaicCore

theorem run_match_arm (sigs : List Sig)
    (σ σx σArm σOut : AState) (live : List Var)
    (x bind : Var) (body : Stmt) (tag : Bool) (pty : Ty) (pv : Val)
    (i : VarInfo) (a0 : Addr) (n : Cnt) (ctx envC : Cnt)
    (c : Config) (rest : List Task) (fl : Cnt)
    (hN : NodupKeys σ) (hAcct : Acct c (envC + fl))
    (henvC : envC = ctx + Cnt.one a0 + n)
    (hcl : ∀ (m' : Mem) (info' : VarInfo) (n' : Cnt),
      (∀ b, 0 < ctx b → m' b = c.mem b) → VarOK m' info' a0 n' →
      EnvOK m' (σ.update x fun _ => info') c.env (ctx + Cnt.one a0 + n'))
    (hel : c.env.lookup x = some a0)
    (hxi : σ.lookup x = some i)
    (hσx : σx = σ.update x (fun j => { j with init := Init.moved, loans := [] }))
    (hbound : bind ∉ σ.map Prod.fst)
    (hw : c.mem a0 = some (Val.variant tag pv))
    (hpayload : Owns c.mem pty pv n)
    (hRun : RunSpec sigs ((bind, ⟨pty, Init.avail, []⟩) :: σx) σArm body)
    (hExit : exitVar σArm live [] bind = .ok σOut)
    (hrenv : (c.result.map Val.refs).getD [] = [])
    (hn : n = 0) :
    ∃ c4, Reaches sigs
      (let c1 : Config := { c with
         mem := (c.mem.set a0 (some Val.gone)).set c.next (some pv)
         next := c.next + 1
         env := (bind, c.next) :: c.env }
       c1.withKs (Task.run body :: Task.exitScope c.next :: rest))
      (c4.withKs rest) ∧ Inv σOut c4 fl ∧ c4.env = c.env ∧ c4.result = c.result ∧
        c4.defers = c.defers ∧ ∀ b, 0 < fl b → c4.mem b = c.mem b := by
  let m1 : Mem := (c.mem.set a0 (some Val.gone)).set c.next (some pv)
  let c1 : Config := { c with mem := m1, next := c.next + 1, env := (bind, c.next) :: c.env }
  have hlt : a0 < c.next := by
    by_cases h : a0 < c.next
    · exact h
    · exfalso
      have hle : c.next ≤ a0 := Nat.le_of_not_lt h
      have hnmem : c.mem a0 = none := hAcct.fresh a0 hle
      rw [hw] at hnmem
      simp at hnmem
  have hne_lt : a0 ≠ c.next := Nat.ne_of_lt hlt
  have hctx_a0 : ctx a0 = 0 := by
    have h1 := hAcct.le a0
    rw [henvC] at h1
    simp [Cnt.add_apply, Cnt.one_apply, hn] at h1
    omega
  have hfl_a0 : fl a0 = 0 := by
    have h1 := hAcct.le a0
    rw [henvC] at h1
    simp [Cnt.add_apply, Cnt.one_apply, hn] at h1
    omega
  have hctx_next : ctx c.next = 0 := by
    have h1 := hAcct.free_next
    rw [henvC] at h1
    have hne : c.next ≠ a0 := fun e => hne_lt e.symm
    simp [Cnt.add_apply, Cnt.one_apply, hn, hne] at h1
    omega
  have hfl_next : fl c.next = 0 := by
    have h1 := hAcct.free_next
    rw [henvC] at h1
    have hne : c.next ≠ a0 := fun e => hne_lt e.symm
    simp [Cnt.add_apply, Cnt.one_apply, hn, hne] at h1
    omega
  have hctxEq : ∀ b, 0 < ctx b → m1 b = c.mem b := by
    intro b hb
    have hb1 : b ≠ a0 := fun e => by rw [e, hctx_a0] at hb; omega
    have hb2 : b ≠ c.next := fun e => by rw [e, hctx_next] at hb; omega
    simp [m1, hb1, hb2]
  have hm1a : m1 a0 = some Val.gone := by
    simp [m1, hne_lt]
  have hvXM : VarOK m1 { i with init := Init.moved, loans := [] } a0 0 :=
    ⟨Val.gone, hm1a, by simp⟩
  have hσx' : σx = σ.update x (fun _ => { i with init := Init.moved, loans := [] }) := by
    rw [hσx]
    exact AState.update_const σ x i _ hN hxi
  have hExm : EnvOK m1 σx c.env (ctx + Cnt.one a0 + 0) := by
    rw [hσx']
    exact hcl m1 { i with init := Init.moved, loans := [] } 0 hctxEq hvXM
  have hm1next : m1 c.next = some pv := by
    simp [m1]
  have hpayload0 : Owns c.mem pty pv 0 := by
    rw [← hn]
    exact hpayload
  have hownP0 : Owns m1 pty pv 0 :=
    Owns.frame hpayload0 (fun b hb => by simp at hb)
  have hvB : VarOK m1 ⟨pty, Init.avail, []⟩ c.next 0 :=
    ⟨pv, hm1next, hownP0⟩
  let envC1 : Cnt := Cnt.one c.next + 0 + (ctx + Cnt.one a0 + 0)
  have hE1 : EnvOK m1 ((bind, ⟨pty, Init.avail, []⟩) :: σx) ((bind, c.next) :: c.env) envC1 :=
    EnvOK.cons bind ⟨pty, Init.avail, []⟩ c.next 0 (ctx + Cnt.one a0 + 0) envC1 σx c.env
      hvB hExm rfl
  have hkeysx : σx.map Prod.fst = σ.map Prod.fst := by
    rw [hσx]
    exact update_keys σ x _
  have hN1 : NodupKeys ((bind, ⟨pty, Init.avail, []⟩) :: σx) := by
    unfold NodupKeys at hN ⊢
    simp only [List.map_cons, List.nodup_cons]
    refine ⟨?_, ?_⟩
    · rw [hkeysx]
      exact hbound
    · rw [hkeysx]
      exact hN
  let cA : Config := { c with mem := c.mem.set a0 (some Val.gone) }
  have hAcctA : Acct cA (envC + fl) := by
    apply hAcct.rewrite (c' := cA)
    · intro b
      by_cases hb : b = a0
      · subst hb
        simp [cA, Mem.set_apply, hw]
      · simp [cA, Mem.set_apply, hb]
    · rfl
  have hAcct1 : Acct c1 ((envC + fl) + Cnt.one c.next) := by
    exact Acct.alloc (c := cA) (c' := c1) (tot := envC + fl) (v := pv) hAcctA
      (by simp [cA, c1, m1]) (by simp [cA, c1])
  have hAcct1' : Acct c1 (envC1 + fl) := by
    apply Acct.congr hAcct1
    apply Cnt.ext
    intro b
    simp [envC1, Cnt.add_apply, Cnt.one_apply, henvC, hn]
    omega
  have hInv1 : Inv ((bind, ⟨pty, Init.avail, []⟩) :: σx) c1 fl :=
    ⟨envC1, hE1, hN1, hAcct1'⟩
  obtain ⟨c3, hr3, hI3, he3, hres3, hde3, hfr3⟩ :=
    hRun c1 (Task.exitScope c.next :: rest) fl hInv1 (by simpa [c1] using hrenv)
  have henv3 : c3.env = (bind, c.next) :: c.env := by simpa [c1] using he3
  obtain ⟨info0, σ0, hArm⟩ := hI3.cons_shape henv3
  rw [hArm] at hI3
  obtain ⟨info, hlinfo, hlin, hσout⟩ := exitVar_inv hExit
  rw [hArm] at hlinfo hσout
  simp only [List.lookup, beq_self_eq_true, Option.some.injEq] at hlinfo
  subst hlinfo
  have hN3 : NodupKeys ((bind, info0) :: σ0) := hI3.choose_spec.2.1
  have hσOut : σOut = σ0 := by
    rw [hσout, filter_head hN3]
  obtain ⟨c4, hr4, hI4, he4, hres4, hde4, hfr4⟩ :=
    exit_scope sigs c3 rest bind c.next info0 σ0 c.env fl hI3 henv3
      (by rw [hres3]; simpa [c1] using hrenv) hlin
  refine ⟨c4, Reaches.trans hr3 hr4, ?_, he4, ?_, ?_, ?_⟩
  · simpa [hσOut] using hI4
  · rw [hres4, hres3]
  · rw [hde4, hde3]
  · intro b hb
    rw [hfr4 b hb, hfr3 b hb]
    have hb1 : b ≠ a0 := fun e => by rw [e] at hb; omega
    have hb2 : b ≠ c.next := fun e => by rw [e] at hb; omega
    simp [c1, m1, hb1, hb2]

theorem run_match_spec (sigs : List Sig)
    (σ σ' : AState) (live : List Var)
    (x y z : Var) (lt rt : Stmt) (i : VarInfo)
    (lty rty : Ty) (σL σR a b : AState)
    (hxi : σ.lookup x = some i)
    (hity : i.ty = Ty.enum lty rty)
    (hinit : i.init = Init.avail)
    (hcopy : (lty.isCopy && rty.isCopy) = true)
    (hy : (σ.lookup y).isNone = true)
    (hz : (σ.lookup z).isNone = true)
    (hA : exitVar σL live [] y = .ok a)
    (hB : exitVar σR live [] z = .ok b)
    (hj : joinStates a b = .ok σ')
    (hLrun : RunSpec sigs ((y, ⟨lty, Init.avail, []⟩) ::
      σ.update x (fun j => { j with init := Init.moved, loans := [] })) σL lt)
    (hRrun : RunSpec sigs ((z, ⟨rty, Init.avail, []⟩) ::
      σ.update x (fun j => { j with init := Init.moved, loans := [] })) σR rt) :
    RunSpec sigs σ σ' (.matchEnum x y lt z rt) := by
  intro c rest fl hI hres
  have hI0 : Inv σ c fl := hI
  obtain ⟨envC, hE, hN, hAcct⟩ := hI
  obtain ⟨a0, n, ctx, hel, hvX, henvC, hcl⟩ := hE.split hN hxi
  obtain ⟨w, hw, hown⟩ := hvX.avail hinit
  rw [hity] at hown
  have hcopy' := hcopy
  simp only [Bool.and_eq_true] at hcopy'
  have hyFresh : y ∉ σ.map Prod.fst := lookup_none_not_mem (by simpa using hy)
  have hzFresh : z ∉ σ.map Prod.fst := lookup_none_not_mem (by simpa using hz)
  have hR0 : NoRefs (c.withKs rest) := (Inv.noRefs hI0 hres).withKs rest
  cases hown with
  | enumLeft _ _ pv _ hpayload =>
    have hstep : step sigs (c.withKs (Task.run (.matchEnum x y lt z rt) :: rest)) =
        some ({ c with
          mem := (c.mem.set a0 (some Val.gone)).set c.next (some pv)
          next := c.next + 1
          env := (y, c.next) :: c.env }.withKs
            (Task.run lt :: Task.exitScope c.next :: rest)) := by
      have hacc : accessRef { c with ks := rest } [] [] Mode.exclusive (.var x) =
          some ⟨a0, []⟩ := by
        have hr : resolve { c with ks := rest } [] (.var x) = some (⟨a0, []⟩, false) := by
          simp [resolve, hel]
        exact accessRef_ok (c := { c with ks := rest }) hR0 (p := .var x) (r := ⟨a0, []⟩)
          (v := false) hr [] Mode.exclusive
      simp only [step, stepStmt, Config.withKs]
      rw [hacc]
      simp [Mem.read, Mem.write, hw, Val.getAt, Val.setAt, Val.whole, Owns.whole hpayload, ensure]
    obtain ⟨c4, hr, hI4, he4, hres4, hde4, hfr4⟩ := run_match_arm sigs σ
      (σ.update x (fun j => { j with init := Init.moved, loans := [] }))
      σL a live x y lt false lty pv i a0 n ctx envC c rest fl
      hN hAcct henvC hcl hel hxi rfl hyFresh hw hpayload hLrun hA hres
      (Owns.copy_zero hpayload hcopy'.1)
    refine ⟨c4, Reaches.step hstep hr, ?_, he4, hres4, hde4, hfr4⟩
    exact Inv.of_join_left hI4 hj
  | enumRight _ _ pv _ hpayload =>
    have hstep : step sigs (c.withKs (Task.run (.matchEnum x y lt z rt) :: rest)) =
        some ({ c with
          mem := (c.mem.set a0 (some Val.gone)).set c.next (some pv)
          next := c.next + 1
          env := (z, c.next) :: c.env }.withKs
            (Task.run rt :: Task.exitScope c.next :: rest)) := by
      have hacc : accessRef { c with ks := rest } [] [] Mode.exclusive (.var x) =
          some ⟨a0, []⟩ := by
        have hr : resolve { c with ks := rest } [] (.var x) = some (⟨a0, []⟩, false) := by
          simp [resolve, hel]
        exact accessRef_ok (c := { c with ks := rest }) hR0 (p := .var x) (r := ⟨a0, []⟩)
          (v := false) hr [] Mode.exclusive
      simp only [step, stepStmt, Config.withKs]
      rw [hacc]
      simp [Mem.read, Mem.write, hw, Val.getAt, Val.setAt, Val.whole, Owns.whole hpayload, ensure]
    obtain ⟨c4, hr, hI4, he4, hres4, hde4, hfr4⟩ := run_match_arm sigs σ
      (σ.update x (fun j => { j with init := Init.moved, loans := [] }))
      σR b live x z rt true rty pv i a0 n ctx envC c rest fl
      hN hAcct henvC hcl hel hxi rfl hzFresh hw hpayload hRrun hB hres
      (Owns.copy_zero hpayload hcopy'.2)
    refine ⟨c4, Reaches.step hstep hr, ?_, he4, hres4, hde4, hfr4⟩
    exact Inv.of_join_right hI4 hj

end MosaicCore
